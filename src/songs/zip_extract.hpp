#pragma once
#include "install/paths.hpp"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <vector>
#include <zlib.h>

namespace songs {

enum class ZipError {
    Ok,
    OpenFailed,
    ReadError,
    InvalidArchive,
    EncryptedUnsupported,
    UnsupportedCompression,
    UnsafePath,
    TooManyEntries,
    SizeLimitExceeded,
    CrcMismatch,
    WriteError,
};

struct ZipLimits {
    uint64_t maxArchiveBytes = 128ull * 1024ull * 1024ull;      // 128 MiB compressed
    uint64_t maxUncompressedTotal = 192ull * 1024ull * 1024ull; // 192 MiB total extracted
    uint64_t maxSingleFileBytes = 128ull * 1024ull * 1024ull;   // 128 MiB per entry
    size_t maxEntries = 64;
};

struct ZipEntryInfo {
    std::string normalizedPath; // "file" or "folder/file"
    uint16_t method = 0;
    uint32_t crc32 = 0;
    uint32_t compSize = 0;
    uint32_t uncompSize = 0;
    uint32_t localHeaderOffset = 0;
};

struct ZipInspectResult {
    ZipError error = ZipError::Ok;
    uint64_t archiveBytes = 0;
    uint64_t totalUncompressedBytes = 0;
    std::vector<ZipEntryInfo> entries;
};

namespace zip_detail {

inline uint16_t rdLe16(const uint8_t *p) {
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

inline uint32_t rdLe32(const uint8_t *p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

inline bool isIgnoredMacOsEntry(std::string_view raw) {
    if (raw.compare(0, 9, "__MACOSX/") == 0) return true;
    if (raw.find("/__MACOSX/") != std::string_view::npos) return true;
    size_t slash = raw.rfind('/');
    std::string_view base = (slash == std::string_view::npos) ? raw : raw.substr(slash + 1);
    if (base.compare(0, 2, "._") == 0 || base == ".DS_Store") return true;
    return false;
}

inline bool validateAndNormalizeEntryPath(std::string_view raw, std::string &out) {
    out.clear();
    if (raw.empty() || raw.size() > 240) return false;
    if (raw.front() == '/' || raw.back() == '/') return false;
    for (unsigned char c : raw) {
        if (c < 0x20u || c == 0x7Fu || c == '\\' || c == ':' || c == '*' || c == '?' ||
            c == '"' || c == '<' || c == '>' || c == '|') {
            return false;
        }
    }
    if (!install::isValidRelativePath(raw)) return false;
    // Allow at most 2 path components: "<file>" or "<pkgDir>/<file>"
    size_t slash = raw.find('/');
    if (slash != std::string_view::npos) {
        if (raw.find('/', slash + 1) != std::string_view::npos) return false;
    }
    out.assign(raw);
    return true;
}

} // namespace zip_detail

inline ZipInspectResult inspectZipFile(const std::string &zipPath,
                                       const ZipLimits &limits = ZipLimits{}) {
    ZipInspectResult res;
    FILE *f = std::fopen(zipPath.c_str(), "rb");
    if (!f) {
        res.error = ZipError::OpenFailed;
        return res;
    }
    if (std::fseek(f, 0, SEEK_END) != 0) {
        std::fclose(f);
        res.error = ZipError::ReadError;
        return res;
    }
    long fsz = std::ftell(f);
    if (fsz < 22) {
        std::fclose(f);
        res.error = ZipError::InvalidArchive;
        return res;
    }
    res.archiveBytes = static_cast<uint64_t>(fsz);
    if (res.archiveBytes > limits.maxArchiveBytes) {
        std::fclose(f);
        res.error = ZipError::SizeLimitExceeded;
        return res;
    }

    // Locate EOCD signature 0x06054b50 in last <= 65557 bytes
    size_t tailLen = static_cast<size_t>(std::min<uint64_t>(res.archiveBytes, 65557ull));
    std::vector<uint8_t> tail(tailLen);
    if (std::fseek(f, static_cast<long>(res.archiveBytes - tailLen), SEEK_SET) != 0 ||
        std::fread(tail.data(), 1, tailLen, f) != tailLen) {
        std::fclose(f);
        res.error = ZipError::ReadError;
        return res;
    }

    size_t eocdOff = tailLen;
    for (size_t i = tailLen - 22;; --i) {
        if (tail[i] == 0x50 && tail[i + 1] == 0x4B && tail[i + 2] == 0x05 && tail[i + 3] == 0x06) {
            uint16_t commentLen = zip_detail::rdLe16(tail.data() + i + 20);
            if (i + 22 + commentLen == tailLen) {
                eocdOff = i;
                break;
            }
        }
        if (i == 0) break;
    }
    if (eocdOff == tailLen) {
        std::fclose(f);
        res.error = ZipError::InvalidArchive;
        return res;
    }

    const uint8_t *eocd = tail.data() + eocdOff;
    uint16_t diskNo = zip_detail::rdLe16(eocd + 4);
    uint16_t cdDisk = zip_detail::rdLe16(eocd + 6);
    uint16_t totalEntries = zip_detail::rdLe16(eocd + 10);
    uint32_t cdSize = zip_detail::rdLe32(eocd + 12);
    uint32_t cdOffset = zip_detail::rdLe32(eocd + 16);

    if (diskNo != 0 || cdDisk != 0 || totalEntries == 0xFFFFu ||
        cdSize == 0xFFFFFFFFu || cdOffset == 0xFFFFFFFFu) {
        std::fclose(f);
        res.error = ZipError::InvalidArchive;
        return res;
    }
    if (static_cast<uint64_t>(cdOffset) + static_cast<uint64_t>(cdSize) > res.archiveBytes ||
        cdSize > 4u * 1024u * 1024u) {
        std::fclose(f);
        res.error = ZipError::InvalidArchive;
        return res;
    }

    std::vector<uint8_t> cd(cdSize);
    if (std::fseek(f, static_cast<long>(cdOffset), SEEK_SET) != 0 ||
        std::fread(cd.data(), 1, cdSize, f) != cdSize) {
        std::fclose(f);
        res.error = ZipError::ReadError;
        return res;
    }
    std::fclose(f);

    size_t pos = 0;
    uint64_t totalUncomp = 0;
    for (uint16_t idx = 0; idx < totalEntries; ++idx) {
        if (pos + 46 > cdSize) {
            res.error = ZipError::InvalidArchive;
            return res;
        }
        const uint8_t *hdr = cd.data() + pos;
        if (zip_detail::rdLe32(hdr) != 0x02014B50u) {
            res.error = ZipError::InvalidArchive;
            return res;
        }
        uint16_t verMadeBy = zip_detail::rdLe16(hdr + 4);
        uint16_t flags = zip_detail::rdLe16(hdr + 8);
        uint16_t method = zip_detail::rdLe16(hdr + 10);
        uint32_t crc = zip_detail::rdLe32(hdr + 16);
        uint32_t compSize = zip_detail::rdLe32(hdr + 20);
        uint32_t uncompSize = zip_detail::rdLe32(hdr + 24);
        uint16_t nameLen = zip_detail::rdLe16(hdr + 28);
        uint16_t extraLen = zip_detail::rdLe16(hdr + 30);
        uint16_t commentLen = zip_detail::rdLe16(hdr + 32);
        uint32_t extAttr = zip_detail::rdLe32(hdr + 38);
        uint32_t localOff = zip_detail::rdLe32(hdr + 42);

        size_t nextPos = pos + 46 + nameLen + extraLen + commentLen;
        if (nextPos > cdSize) {
            res.error = ZipError::InvalidArchive;
            return res;
        }
        std::string_view rawName(reinterpret_cast<const char *>(hdr + 46), nameLen);
        pos = nextPos;

        // Reject encrypted entries
        if (flags & 0x0001u) {
            res.error = ZipError::EncryptedUnsupported;
            return res;
        }
        // Reject POSIX symlinks (UNIX mode 0120000 in upper 16 bits of external attributes)
        if ((verMadeBy >> 8) == 3u) {
            uint32_t mode = (extAttr >> 16) & 0xF000u;
            if (mode == 0xA000u) {
                res.error = ZipError::UnsafePath;
                return res;
            }
        }
        if (zip_detail::isIgnoredMacOsEntry(rawName)) {
            continue;
        }
        // Directory entry: validate its prefix path safely, then skip creation
        if (!rawName.empty() && rawName.back() == '/') {
            std::string trimmed(rawName.substr(0, rawName.size() - 1));
            std::string dummy;
            if (!trimmed.empty() && !zip_detail::validateAndNormalizeEntryPath(trimmed, dummy)) {
                res.error = ZipError::UnsafePath;
                return res;
            }
            continue;
        }
        if (res.entries.size() >= limits.maxEntries) {
            res.error = ZipError::TooManyEntries;
            return res;
        }
        if (method != 0u && method != 8u) {
            res.error = ZipError::UnsupportedCompression;
            return res;
        }
        if (uncompSize > limits.maxSingleFileBytes ||
            compSize > res.archiveBytes ||
            totalUncomp > limits.maxUncompressedTotal - uncompSize) {
            res.error = ZipError::SizeLimitExceeded;
            return res;
        }
        if (method == 0u && compSize != uncompSize) {
            res.error = ZipError::InvalidArchive;
            return res;
        }

        std::string norm;
        if (!zip_detail::validateAndNormalizeEntryPath(rawName, norm)) {
            res.error = ZipError::UnsafePath;
            return res;
        }
        totalUncomp += uncompSize;
        res.entries.push_back(ZipEntryInfo{std::move(norm), method, crc, compSize, uncompSize, localOff});
    }

    if (res.entries.empty()) {
        res.error = ZipError::InvalidArchive;
        return res;
    }
    res.totalUncompressedBytes = totalUncomp;
    return res;
}

inline ZipError extractZipEntryToFile(const std::string &zipPath, const ZipEntryInfo &entry,
                                      const std::string &destPath,
                                      const ZipLimits &limits = ZipLimits{}) {
    FILE *in = std::fopen(zipPath.c_str(), "rb");
    if (!in) return ZipError::OpenFailed;

    uint8_t lhdr[30]{};
    if (std::fseek(in, static_cast<long>(entry.localHeaderOffset), SEEK_SET) != 0 ||
        std::fread(lhdr, 1, 30, in) != 30 ||
        zip_detail::rdLe32(lhdr) != 0x04034B50u) {
        std::fclose(in);
        return ZipError::InvalidArchive;
    }
    uint16_t lNameLen = zip_detail::rdLe16(lhdr + 26);
    uint16_t lExtraLen = zip_detail::rdLe16(lhdr + 28);
    uint64_t dataOff = static_cast<uint64_t>(entry.localHeaderOffset) + 30ull + lNameLen + lExtraLen;
    if (std::fseek(in, static_cast<long>(dataOff), SEEK_SET) != 0) {
        std::fclose(in);
        return ZipError::InvalidArchive;
    }

    FILE *out = std::fopen(destPath.c_str(), "wb");
    if (!out) {
        std::fclose(in);
        return ZipError::WriteError;
    }

    constexpr size_t kChunk = 32768;
    std::vector<uint8_t> inBuf(kChunk);
    uLong runningCrc = crc32(0L, Z_NULL, 0);
    uint64_t written = 0;
    ZipError err = ZipError::Ok;

    if (entry.method == 0u) {
        uint64_t rem = entry.compSize;
        while (rem > 0) {
            size_t want = static_cast<size_t>(std::min<uint64_t>(rem, kChunk));
            if (std::fread(inBuf.data(), 1, want, in) != want) {
                err = ZipError::ReadError;
                break;
            }
            if (std::fwrite(inBuf.data(), 1, want, out) != want) {
                err = ZipError::WriteError;
                break;
            }
            runningCrc = crc32(runningCrc, inBuf.data(), static_cast<uInt>(want));
            written += want;
            rem -= want;
        }
    } else if (entry.method == 8u) {
        std::vector<uint8_t> outBuf(kChunk);
        z_stream zs{};
        if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) {
            err = ZipError::InvalidArchive;
        } else {
            uint64_t rem = entry.compSize;
            int zret = Z_OK;
            while (err == ZipError::Ok && zret != Z_STREAM_END) {
                if (zs.avail_in == 0) {
                    if (rem == 0) {
                        err = ZipError::InvalidArchive;
                        break;
                    }
                    size_t want = static_cast<size_t>(std::min<uint64_t>(rem, kChunk));
                    if (std::fread(inBuf.data(), 1, want, in) != want) {
                        err = ZipError::ReadError;
                        break;
                    }
                    zs.next_in = inBuf.data();
                    zs.avail_in = static_cast<uInt>(want);
                    rem -= want;
                }
                zs.next_out = outBuf.data();
                zs.avail_out = static_cast<uInt>(kChunk);
                zret = inflate(&zs, Z_NO_FLUSH);
                if (zret != Z_OK && zret != Z_STREAM_END) {
                    err = ZipError::InvalidArchive;
                    break;
                }
                size_t have = kChunk - zs.avail_out;
                if (have > 0) {
                    if (written + have > entry.uncompSize || written + have > limits.maxSingleFileBytes) {
                        err = ZipError::SizeLimitExceeded;
                        break;
                    }
                    if (std::fwrite(outBuf.data(), 1, have, out) != have) {
                        err = ZipError::WriteError;
                        break;
                    }
                    runningCrc = crc32(runningCrc, outBuf.data(), static_cast<uInt>(have));
                    written += have;
                }
            }
            inflateEnd(&zs);
        }
    } else {
        err = ZipError::UnsupportedCompression;
    }

    if (std::fflush(out) != 0 && err == ZipError::Ok) err = ZipError::WriteError;
    std::fclose(out);
    std::fclose(in);

    if (err == ZipError::Ok) {
        if (written != entry.uncompSize) {
            err = ZipError::SizeLimitExceeded;
        } else if (static_cast<uint32_t>(runningCrc) != entry.crc32) {
            err = ZipError::CrcMismatch;
        }
    }
    if (err != ZipError::Ok) {
        std::remove(destPath.c_str());
    }
    return err;
}

} // namespace songs
