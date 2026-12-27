#include "install/manager.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

namespace install {
namespace {

uint32_t readLe32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) |
           (uint32_t(p[3]) << 24);
}

uint64_t readLe64(const uint8_t* p) {
    return uint64_t(readLe32(p)) | (uint64_t(readLe32(p + 4)) << 32);
}

uint32_t readBe32(const uint8_t* p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) |
           uint32_t(p[3]);
}

std::string toLowerAscii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

std::string readCStringSanitized(const uint8_t* data, size_t maxLen) {
    std::string out;
    for (size_t i = 0; i < maxLen && data[i] != 0; ++i) {
        unsigned char c = data[i];
        if (c >= 0x20u && c <= 0x7eu) out.push_back(static_cast<char>(c));
    }
    return out;
}

FsError readExact(ReadHandle& h, uint8_t* dst, size_t count, size_t& outRead) {
    outRead = 0;
    while (outRead < count) {
        size_t chunk = 0;
        FsError err = h.read(dst + outRead, count - outRead, chunk);
        if (err != FsError::Ok) return err;
        if (chunk == 0) break;
        outRead += chunk;
    }
    return FsError::Ok;
}

std::string trimAscii(std::string_view s) {
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r')) ++start;
    size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t' || s[end - 1] == '\r')) --end;
    return std::string(s.substr(start, end - start));
}

bool parseQuotedTomlValue(std::string_view raw, std::string& out) {
    std::string trimmed = trimAscii(raw);
    if (trimmed.size() < 2) return false;
    char quote = trimmed.front();
    if (quote != '"' && quote != '\'') return false;
    size_t close = trimmed.find(quote, 1);
    if (close == std::string::npos) return false;
    out = trimmed.substr(1, close - 1);
    return true;
}

bool resolveContainedOverride(const std::string& root,
                              const std::string& value,
                              std::string& resolvedOut) {
    if (value.empty() || hasUnsafeChars(value)) return false;
    // Check absolute path (must be contained inside root; accept /switch/... mapped to sdmc:/switch/...)
    if (value.front() == '/' || value.compare(0, 6, "sdmc:/") == 0) {
        std::string cand = value;
        if (root.compare(0, 6, "sdmc:/") == 0 && value.front() == '/') {
            cand = "sdmc:" + value;
        }
        if (!isContainedInRoot(root, cand)) return false;
        resolvedOut = cand;
        return true;
    }
    // Relative path under root
    return joinUnderRoot(root, value, resolvedOut);
}

bool isHexProfileDir(std::string_view name) {
    if (name.size() != 16) return false;
    for (unsigned char c : name) {
        if (!std::isxdigit(c)) return false;
    }
    return true;
}

} // namespace

bool Manager::isDlTextPakName(std::string_view name) {
    std::string lo = toLowerAscii(name);
    constexpr std::string_view suffix = "_text.pak.xen";
    if (lo.size() <= 2u + suffix.size()) return false;
    if (lo.compare(0, 2, "dl") != 0) return false;
    if (lo.compare(lo.size() - suffix.size(), suffix.size(), suffix) != 0) return false;
    for (size_t i = 2; i < lo.size() - suffix.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(lo[i]))) return false;
    }
    return true;
}

std::string Manager::formatBytes(uint64_t bytes) {
    char buf[48];
    constexpr double kKiB = 1024.0;
    constexpr double kMiB = 1024.0 * 1024.0;
    constexpr double kGiB = 1024.0 * 1024.0 * 1024.0;
    if (bytes >= uint64_t(1024) * 1024 * 1024) {
        std::snprintf(buf, sizeof buf, "%.2f GiB", bytes / kGiB);
    } else if (bytes >= uint64_t(1024) * 1024) {
        std::snprintf(buf, sizeof buf, "%.1f MiB", bytes / kMiB);
    } else if (bytes >= 1024u) {
        std::snprintf(buf, sizeof buf, "%.1f KiB", bytes / kKiB);
    } else {
        std::snprintf(buf, sizeof buf, "%llu B", static_cast<unsigned long long>(bytes));
    }
    return std::string(buf);
}

bool Manager::validateNroHeader(const ReadOnlyFs& fs,
                                const std::string& path,
                                uint64_t fileSize,
                                InstallationReport& report) {
    report.nroChecked = true;
    report.nroSize = fileSize;
    report.nroStructValid = false;
    report.nroError = NroError::None;
    if (fileSize < 128u) {
        report.nroError = NroError::TooSmall;
        return false;
    }
    std::unique_ptr<ReadHandle> handle;
    FsError err = fs.openRead(path, handle);
    if (err != FsError::Ok || !handle) {
        report.nroError = NroError::ReadError;
        report.hadIoError = true;
        report.lastFsError = err;
        report.errorDetail = "Unable to open gh3-nx.nro";
        return false;
    }
    uint8_t hdr[128]{};
    size_t got = 0;
    err = readExact(*handle, hdr, sizeof hdr, got);
    if (err != FsError::Ok) {
        report.nroError = NroError::ReadError;
        report.hadIoError = true;
        report.lastFsError = err;
        report.errorDetail = "Read error in gh3-nx.nro header";
        return false;
    }
    if (got < sizeof hdr) {
        report.nroError = NroError::TooSmall;
        return false;
    }
    if (std::memcmp(hdr + 16, "NRO0", 4) != 0) {
        report.nroError = NroError::BadMagic;
        return false;
    }
    uint32_t version = readLe32(hdr + 20);
    if (version != 0u) {
        report.nroError = NroError::BadVersion;
        return false;
    }
    uint32_t nroSize = readLe32(hdr + 24);
    report.nroCodeSize = nroSize;
    if (nroSize < 4096u || uint64_t(nroSize) > fileSize) {
        report.nroError = NroError::SizeMismatch;
        return false;
    }
    uint64_t end = 0;
    for (int i = 0; i < 3; ++i) {
        uint32_t off = readLe32(hdr + 32 + i * 8);
        uint32_t len = readLe32(hdr + 36 + i * 8);
        if (uint64_t(off) != end || len == 0u || (len % 4096u) != 0u) {
            report.nroError = NroError::BadSegments;
            return false;
        }
        end += len;
    }
    if (end != nroSize) {
        report.nroError = NroError::BadSegments;
        return false;
    }

    uint64_t tailSize = fileSize - uint64_t(nroSize);
    if (tailSize > 0u) {
        if (tailSize < 56u) {
            report.nroError = NroError::BadAssetBounds;
            return false;
        }
        err = handle->seek(nroSize);
        if (err != FsError::Ok) {
            report.nroError = NroError::ReadError;
            report.hadIoError = true;
            report.lastFsError = err;
            report.errorDetail = "Seek error in gh3-nx.nro ASET";
            return false;
        }
        uint8_t aset[56]{};
        got = 0;
        err = readExact(*handle, aset, sizeof aset, got);
        if (err != FsError::Ok) {
            report.nroError = NroError::ReadError;
            report.hadIoError = true;
            report.lastFsError = err;
            report.errorDetail = "Read error in gh3-nx.nro ASET";
            return false;
        }
        if (got < sizeof aset || std::memcmp(aset, "ASET", 4) != 0 || readLe32(aset + 4) != 0u) {
            report.nroError = NroError::BadAssetBounds;
            return false;
        }
        report.nroHasAsset = true;
        uint64_t nacpOff = 0, nacpSize = 0;
        for (int s = 0; s < 3; ++s) {
            uint64_t secOff = readLe64(aset + 8 + s * 16);
            uint64_t secSize = readLe64(aset + 16 + s * 16);
            if (secSize > 0u) {
                if (secOff < 56u || secOff > tailSize || secSize > tailSize - secOff) {
                    report.nroError = NroError::BadAssetBounds;
                    return false;
                }
            }
            if (s == 1) {
                nacpOff = secOff;
                nacpSize = secSize;
            }
        }
        if (nacpSize >= 0x4000u) {
            if (handle->seek(uint64_t(nroSize) + nacpOff) == FsError::Ok) {
                uint8_t nameBuf[512]{};
                size_t nameRead = 0;
                if (readExact(*handle, nameBuf, sizeof nameBuf, nameRead) == FsError::Ok &&
                    nameRead == sizeof nameBuf) {
                    report.nroNacpName = readCStringSanitized(nameBuf, sizeof nameBuf);
                }
            }
            if (handle->seek(uint64_t(nroSize) + nacpOff + 0x3060u) == FsError::Ok) {
                uint8_t verBuf[16]{};
                size_t verRead = 0;
                if (readExact(*handle, verBuf, sizeof verBuf, verRead) == FsError::Ok &&
                    verRead == sizeof verBuf) {
                    report.nroNacpVersion = readCStringSanitized(verBuf, sizeof verBuf);
                }
            }
        }
    }

    report.nroStructValid = true;
    return true;
}

bool Manager::validateXexHeader(const ReadOnlyFs& fs,
                                const std::string& path,
                                uint64_t fileSize,
                                InstallationReport& report) {
    report.xexChecked = true;
    report.xexSize = fileSize;
    report.xexStructValid = false;
    report.xexError = XexError::None;
    if (fileSize < 0x18u) {
        report.xexError = XexError::TooSmall;
        return false;
    }
    std::unique_ptr<ReadHandle> handle;
    FsError err = fs.openRead(path, handle);
    if (err != FsError::Ok || !handle) {
        report.xexError = XexError::ReadError;
        report.hadIoError = true;
        report.lastFsError = err;
        report.errorDetail = "Unable to open default.xex";
        return false;
    }
    const size_t toRead = fileSize < 65536u ? static_cast<size_t>(fileSize) : 65536u;
    std::vector<uint8_t> buf(toRead);
    size_t got = 0;
    err = readExact(*handle, buf.data(), toRead, got);
    if (err != FsError::Ok) {
        report.xexError = XexError::ReadError;
        report.hadIoError = true;
        report.lastFsError = err;
        report.errorDetail = "Read error in default.xex header";
        return false;
    }
    if (got < 0x18u) {
        report.xexError = XexError::TooSmall;
        return false;
    }
    if (std::memcmp(buf.data(), "XEX2", 4) != 0) {
        report.xexError = XexError::BadMagic;
        return false;
    }
    uint32_t optCount = readBe32(buf.data() + 0x14);
    if (optCount == 0u || optCount > 512u || 0x18u + size_t(optCount) * 8u > got) {
        report.xexError = XexError::BadHeaders;
        return false;
    }
    for (uint32_t i = 0; i < optCount; ++i) {
        uint32_t key = readBe32(buf.data() + 0x18 + i * 8);
        uint32_t val = readBe32(buf.data() + 0x1c + i * 8);
        if (key == 0x00010100u) {
            report.xexEntryPoint = val;
        } else if (key == 0x00040006u) {
            if (uint64_t(val) + 16u > got) {
                report.xexError = XexError::BadHeaders;
                return false;
            }
            report.xexMediaId = readBe32(buf.data() + val);
            report.xexTitleId = readBe32(buf.data() + val + 12);
        }
    }
    if (report.xexTitleId == 0u || report.xexEntryPoint == 0u) {
        report.xexError = XexError::BadHeaders;
        return false;
    }
    report.xexStructValid = true;
    return true;
}

void Manager::inspectConfigOverrides(const std::string& root, InstallationReport& report) const {
    if (!report.configExists) return;
    if (report.configSize > 65536u) {
        report.hadIoError = true;
        report.errorDetail = "gh3.toml exceeds safe size bound";
        return;
    }
    std::unique_ptr<ReadHandle> handle;
    FsError err = fs_.openRead(report.configPath, handle);
    if (err != FsError::Ok || !handle) {
        report.hadIoError = true;
        report.lastFsError = err;
        report.errorDetail = "Unable to read gh3.toml";
        return;
    }
    std::vector<uint8_t> data(static_cast<size_t>(report.configSize));
    size_t got = 0;
    err = readExact(*handle, data.data(), data.size(), got);
    if (err != FsError::Ok) {
        report.hadIoError = true;
        report.lastFsError = err;
        report.errorDetail = "Read error in gh3.toml";
        return;
    }
    report.configReadable = true;
    std::string text(reinterpret_cast<const char*>(data.data()), got);
    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        std::string_view line =
            nl == std::string::npos ? std::string_view(text).substr(pos)
                                    : std::string_view(text).substr(pos, nl - pos);
        pos = nl == std::string::npos ? text.size() : nl + 1;
        size_t hash = line.find('#');
        if (hash != std::string_view::npos) line = line.substr(0, hash);
        size_t eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        std::string key = trimAscii(line.substr(0, eq));
        if (key != "game_data_root" && key != "user_data_root") continue;
        std::string val;
        if (!parseQuotedTomlValue(line.substr(eq + 1), val)) continue;
        std::string resolved;
        if (!resolveContainedOverride(root, val, resolved)) {
            report.pathEscapeDetected = true;
            report.hadPathError = true;
            report.errorDetail = "Config override escapes installation root";
            return;
        }
        if (key == "game_data_root") {
            report.gameRootPath = resolved;
        } else if (key == "user_data_root") {
            report.userRootPath = resolved;
        }
    }
}

void Manager::inspectSavesAndAchievements(InstallationReport& report) const {
    if (report.userRootPath.empty()) return;
    auto userSt = fs_.stat(report.userRootPath);
    if (userSt.error != FsError::Ok || !userSt.isDir) return;

    std::vector<DirEntry> entries;
    if (fs_.listDir(report.userRootPath, entries, 64) == FsError::Ok) {
        for (const auto& ent : entries) {
            if (!ent.isDir || !isHexProfileDir(ent.name)) continue;
            if (toLowerAscii(ent.name) == "0000000000000000") continue;
            std::string saveDir;
            if (!joinUnderRoot(report.userRootPath, ent.name + "/415607F7/00000001", saveDir)) {
                continue;
            }
            auto saveSt = fs_.stat(saveDir);
            if (saveSt.error != FsError::Ok || !saveSt.isDir) continue;
            unsigned profileFiles = 0;
            std::vector<DirEntry> level1;
            if (fs_.listDir(saveDir, level1, 64) == FsError::Ok) {
                for (const auto& l1 : level1) {
                    if (l1.isFile) {
                        ++profileFiles;
                    } else if (l1.isDir && isValidSegment(l1.name)) {
                        std::string sub;
                        if (joinUnderRoot(saveDir, l1.name, sub)) {
                            std::vector<DirEntry> level2;
                            if (fs_.listDir(sub, level2, 64) == FsError::Ok) {
                                for (const auto& l2 : level2) {
                                    if (l2.isFile) ++profileFiles;
                                }
                            }
                        }
                    }
                }
            }
            if (profileFiles > 0) {
                ++report.saveProfileCount;
                report.saveFileCount += profileFiles;
                report.savesFound = true;
            }
        }
    }

    std::string achDir;
    if (joinUnderRoot(report.userRootPath, "achievements", achDir)) {
        auto ast = fs_.stat(achDir);
        report.achievementsDirExists = (ast.error == FsError::Ok && ast.isDir);
        if (report.achievementsDirExists) {
            std::string achFile;
            if (joinUnderRoot(achDir, "415607F7.toml", achFile)) {
                auto fst = fs_.stat(achFile);
                if (fst.error == FsError::Ok && fst.isFile) {
                    report.achievementsFileExists = true;
                    report.achievementsSize = fst.size;
                }
            }
        }
    }
}

void Manager::inspectCustomSongs(InstallationReport& report) const {
    if (report.userRootPath.empty()) return;
    std::string dlcDir;
    if (!joinUnderRoot(report.userRootPath, "0000000000000000/415607F7/00000002", dlcDir)) return;
    auto dlcSt = fs_.stat(dlcDir);
    if (dlcSt.error != FsError::Ok || !dlcSt.isDir) return;
    report.customSongsDirExists = true;

    std::vector<DirEntry> subdirs;
    if (fs_.listDir(dlcDir, subdirs, 256) != FsError::Ok) return;
    for (const auto& sub : subdirs) {
        if (!sub.isDir || !isValidSegment(sub.name)) continue;
        std::string subPath;
        if (!joinUnderRoot(dlcDir, sub.name, subPath)) continue;
        if (sub.name == "_gh3ns_catalog_cache") {
            report.mergedCatalogExists = true;
            std::string sigPath, basePak, textPak;
            if (joinUnderRoot(subPath, ".manifest_sig", sigPath) &&
                joinUnderRoot(subPath, "dl2000000000.pak.xen", basePak) &&
                joinUnderRoot(subPath, "dl2000000000_text.pak.xen", textPak)) {
                auto s1 = fs_.stat(sigPath);
                auto s2 = fs_.stat(basePak);
                auto s3 = fs_.stat(textPak);
                report.mergedCatalogValid =
                    s1.error == FsError::Ok && s1.isFile && s1.size > 0 &&
                    s2.error == FsError::Ok && s2.isFile && s2.size >= 0x1000u &&
                    s3.error == FsError::Ok && s3.isFile && s3.size >= 0x1000u;
            }
            continue;
        }
        ++report.customSongDirsTotal;
        std::vector<DirEntry> files;
        if (fs_.listDir(subPath, files, 64) != FsError::Ok) continue;
        bool hasTextPak = false;
        for (const auto& f : files) {
            if (f.isFile && isDlTextPakName(f.name)) {
                hasTextPak = true;
                break;
            }
        }
        if (hasTextPak) ++report.customSongPackages;
    }
}

void Manager::inspectDataDirs(InstallationReport& report) const {
    if (!report.gameDataDirExists) return;
    report.dataDirsChecked = 0;
    report.dataDirsPresent = 0;
    for (size_t i = 0; i < manifest_.requiredDataDirCount; ++i) {
        std::string dirPath;
        if (!joinUnderRoot(report.dataDirPath, manifest_.requiredDataDirs[i], dirPath)) {
            report.hadPathError = true;
            return;
        }
        ++report.dataDirsChecked;
        auto st = fs_.stat(dirPath);
        if (st.error == FsError::Ok && st.isDir) {
            ++report.dataDirsPresent;
        } else if (st.error != FsError::NotFound) {
            report.hadIoError = true;
            report.lastFsError = st.error;
            report.errorDetail = "Error inspecting DATA directories";
            return;
        }
    }
}

std::vector<CandidateInstall> Manager::discoverAlternatives(const DiscoveryConfig& config) const {
    std::vector<CandidateInstall> out;
    if (!config.scanAlternatives || !isValidRootPath(config.switchRoot)) return out;
    std::string normDefault = normalizeRootPath(config.defaultRoot);
    std::string normSwitch = normalizeRootPath(config.switchRoot);

    std::vector<DirEntry> dirs;
    if (fs_.listDir(normSwitch, dirs, config.maxSwitchScanDirs) != FsError::Ok) return out;
    std::sort(dirs.begin(), dirs.end(),
              [](const DirEntry& a, const DirEntry& b) { return a.name < b.name; });

    for (const auto& d : dirs) {
        if (out.size() >= config.maxAlternatives) break;
        if (!d.isDir || !isValidSegment(d.name)) continue;
        std::string candRoot;
        if (!joinUnderRoot(normSwitch, d.name, candRoot)) continue;
        if (candRoot == normDefault) continue;

        std::string nroP, tomlP, xexP, flatXexP, dataP, flatDataP;
        if (!joinUnderRoot(candRoot, "gh3-nx.nro", nroP) ||
            !joinUnderRoot(candRoot, "gh3.toml", tomlP) ||
            !joinUnderRoot(candRoot, "game/default.xex", xexP) ||
            !joinUnderRoot(candRoot, "default.xex", flatXexP) ||
            !joinUnderRoot(candRoot, "game/DATA", dataP) ||
            !joinUnderRoot(candRoot, "DATA", flatDataP)) {
            continue;
        }
        bool hasNro = fs_.stat(nroP).isFile;
        bool hasConfig = fs_.stat(tomlP).isFile;
        bool hasXex = fs_.stat(xexP).isFile || fs_.stat(flatXexP).isFile;
        bool hasData = fs_.stat(dataP).isDir || fs_.stat(flatDataP).isDir;

        if (hasNro || (hasConfig && hasXex)) {
            out.push_back({candRoot, hasNro, hasConfig, hasXex, hasData});
        }
    }
    return out;
}

InstallState Manager::classify(const InstallationReport& r, const Manifest& manifest) {
    if (r.hadPathError || r.pathEscapeDetected || r.hadIoError) {
        return InstallState::VerificationError;
    }
    if (!r.rootExists || (!r.nroExists && !r.xexExists && !r.configExists && !r.gameDataDirExists)) {
        return InstallState::NotFound;
    }
    if (!r.nroExists || !r.xexExists || !r.gameDataDirExists || !r.configExists) {
        return InstallState::Incomplete;
    }
    if (!r.nroStructValid || !r.xexStructValid) {
        return InstallState::Corrupted;
    }
    if (r.xexKnownUnsupported || (r.xexTitleId != 0x415607F7u)) {
        return InstallState::Unsupported;
    }
    if (!r.xexSupported) {
        return InstallState::Unsupported;
    }
    if (r.dataDirsChecked > 0 && r.dataDirsPresent < r.dataDirsChecked) {
        return InstallState::Incomplete;
    }
    if (r.dataCoreFilesMissing > 0) {
        return InstallState::Incomplete;
    }
    if (r.dataCoreFilesSizeMismatch > 0) {
        return InstallState::Corrupted;
    }
    if (r.verificationScope == VerificationScope::None || r.wasCancelled) {
        return InstallState::Unverified;
    }
    if (!r.nroHashed || !r.xexHashed) {
        return InstallState::VerificationError;
    }
    if (!r.xexHashMatchesSupported) {
        return InstallState::Corrupted;
    }
    if (r.nroHashKnown) {
        const KnownBuild* b = findBuildBySha256(manifest, r.nroSha256);
        if (b && b->hasExactSize && r.nroSize != b->expectedSize) {
            return InstallState::Corrupted;
        }
        return InstallState::Ready;
    }
    // Structurally valid NRO whose SHA-256 is not in the manifest: NEVER corrupted or unsupported.
    return InstallState::UnknownBuild;
}

InstallationReport Manager::discover(const DiscoveryConfig& config) const {
    InstallationReport r;
    r.rootPath = normalizeRootPath(config.defaultRoot);
    if (r.rootPath.empty()) {
        r.hadPathError = true;
        r.errorDetail = "Invalid installation root path";
        r.state = InstallState::VerificationError;
        return r;
    }

    uint64_t freeBytes = 0;
    if (fs_.freeSpace(r.rootPath, freeBytes) == FsError::Ok) {
        r.freeSpaceKnown = true;
        r.freeSpaceBytes = freeBytes;
    } else if (isValidRootPath(config.switchRoot) &&
               fs_.freeSpace(config.switchRoot, freeBytes) == FsError::Ok) {
        r.freeSpaceKnown = true;
        r.freeSpaceBytes = freeBytes;
    }

    r.alternatives = discoverAlternatives(config);

    auto rootSt = fs_.stat(r.rootPath);
    if (rootSt.error == FsError::NotFound) {
        r.rootExists = false;
        r.state = InstallState::NotFound;
        return r;
    }
    if (rootSt.error != FsError::Ok) {
        r.hadIoError = true;
        r.lastFsError = rootSt.error;
        r.errorDetail = rootSt.isSymlink ? "Symlink rejected at installation root"
                                         : "Unable to access installation directory";
        r.state = InstallState::VerificationError;
        return r;
    }
    if (!rootSt.isDir) {
        r.hadPathError = true;
        r.errorDetail = "Installation root is not a directory";
        r.state = InstallState::VerificationError;
        return r;
    }
    r.rootExists = true;

    if (!joinUnderRoot(r.rootPath, "gh3-nx.nro", r.executablePath) ||
        !joinUnderRoot(r.rootPath, "gh3.toml", r.configPath) ||
        !joinUnderRoot(r.rootPath, "game", r.gameRootPath) ||
        !joinUnderRoot(r.rootPath, "gh3", r.userRootPath)) {
        r.hadPathError = true;
        r.errorDetail = "Failed to construct safe installation paths";
        r.state = InstallState::VerificationError;
        return r;
    }
    if (!config.nroOverride.empty() && isSafeExecutablePath(config.nroOverride)) {
        r.executablePath = config.nroOverride;
    }

    // Config presence and safe contained override check
    auto cfgSt = fs_.stat(r.configPath);
    if (cfgSt.error == FsError::Ok && cfgSt.isFile) {
        r.configExists = true;
        r.configSize = cfgSt.size;
        inspectConfigOverrides(r.rootPath, r);
        if (r.hadPathError || r.hadIoError) {
            r.state = classify(r, manifest_);
            return r;
        }
    } else if (cfgSt.error != FsError::NotFound) {
        r.hadIoError = true;
        r.lastFsError = cfgSt.error;
        r.errorDetail = "Unable to inspect gh3.toml";
        r.state = InstallState::VerificationError;
        return r;
    }

    // Optional LICENSES.txt
    std::string licPath;
    if (joinUnderRoot(r.rootPath, "LICENSES.txt", licPath)) {
        auto licSt = fs_.stat(licPath);
        r.licensesExists = (licSt.error == FsError::Ok && licSt.isFile);
    }

    // Executable presence + structural validation
    auto nroSt = fs_.stat(r.executablePath);
    if (nroSt.error == FsError::Ok && nroSt.isFile) {
        r.nroExists = true;
        r.nroSize = nroSt.size;
        validateNroHeader(fs_, r.executablePath, nroSt.size, r);
        if (r.nroStructValid && !r.nroNacpVersion.empty()) {
            r.versionSource = VersionSource::NacpHintOnly;
        }
    } else if (nroSt.error != FsError::NotFound) {
        r.hadIoError = true;
        r.lastFsError = nroSt.error;
        r.errorDetail = nroSt.isSymlink ? "Symlink rejected for gh3-nx.nro"
                                        : "Unable to inspect gh3-nx.nro";
        r.state = InstallState::VerificationError;
        return r;
    }

    // Game data root (standard <root>/game/ or flat <root>/)
    std::string stdXex, stdData;
    bool stdValid = joinUnderRoot(r.gameRootPath, "default.xex", stdXex) &&
                    joinUnderRoot(r.gameRootPath, "DATA", stdData);
    auto stdXexSt = stdValid ? fs_.stat(stdXex) : StatInfo{FsError::InvalidPath};
    auto stdDataSt = stdValid ? fs_.stat(stdData) : StatInfo{FsError::InvalidPath};

    if ((stdXexSt.error == FsError::Ok && stdXexSt.isFile) ||
        (stdDataSt.error == FsError::Ok && stdDataSt.isDir)) {
        r.xexPath = stdXex;
        r.dataDirPath = stdData;
        r.flatGameLayout = false;
    } else {
        std::string flatXex, flatData;
        if (joinUnderRoot(r.rootPath, "default.xex", flatXex) &&
            joinUnderRoot(r.rootPath, "DATA", flatData)) {
            auto fxSt = fs_.stat(flatXex);
            auto fdSt = fs_.stat(flatData);
            if ((fxSt.error == FsError::Ok && fxSt.isFile) ||
                (fdSt.error == FsError::Ok && fdSt.isDir)) {
                r.gameRootPath = r.rootPath;
                r.xexPath = flatXex;
                r.dataDirPath = flatData;
                r.flatGameLayout = true;
            } else {
                r.xexPath = stdXex;
                r.dataDirPath = stdData;
            }
        }
    }

    if (!r.xexPath.empty()) {
        auto xexSt = fs_.stat(r.xexPath);
        if (xexSt.error == FsError::Ok && xexSt.isFile) {
            r.xexExists = true;
            r.xexSize = xexSt.size;
            if (validateXexHeader(fs_, r.xexPath, xexSt.size, r)) {
                const KnownXexRevision* rev = findRevisionByHeader(
                    manifest_, r.xexTitleId, r.xexMediaId, r.xexEntryPoint);
                if (rev) {
                    r.xexRevisionId = rev->id;
                    r.xexRevisionLabel = rev->label;
                    r.xexSupported = rev->supported;
                    r.xexKnownUnsupported = !rev->supported;
                } else if (r.xexTitleId != 0x415607F7u) {
                    r.xexKnownUnsupported = true;
                }
            }
        } else if (xexSt.error != FsError::NotFound) {
            r.hadIoError = true;
            r.lastFsError = xexSt.error;
            r.errorDetail = xexSt.isSymlink ? "Symlink rejected for default.xex"
                                            : "Unable to inspect default.xex";
            r.state = InstallState::VerificationError;
            return r;
        }
    }

    if (!r.dataDirPath.empty()) {
        auto dataSt = fs_.stat(r.dataDirPath);
        if (dataSt.error == FsError::Ok && dataSt.isDir) {
            r.gameDataDirExists = true;
            inspectDataDirs(r);
        } else if (dataSt.error != FsError::NotFound) {
            r.hadIoError = true;
            r.lastFsError = dataSt.error;
            r.errorDetail = "Unable to inspect DATA directory";
            r.state = InstallState::VerificationError;
            return r;
        }
    }

    inspectSavesAndAchievements(r);
    inspectCustomSongs(r);

    r.state = classify(r, manifest_);
    return r;
}

VerificationJob::VerificationJob(const Manager& manager, const DiscoveryConfig& config)
    : manager_(manager), config_(config) {
    phase_ = VerificationPhase::Discovering;
}

void VerificationJob::cancel() {
    cancelRequested_.store(true, std::memory_order_relaxed);
}

bool VerificationJob::isDone() const {
    return phase_ == VerificationPhase::Completed || phase_ == VerificationPhase::Cancelled;
}

VerificationProgress VerificationJob::progress() const {
    VerificationProgress p;
    p.phase = phase_;
    p.bytesDone = bytesDone_;
    p.bytesTotal = bytesTotal_;
    p.filesChecked = static_cast<unsigned>(dataFileIndex_);
    p.filesTotal = static_cast<unsigned>(manager_.manifest().coreDataFileCount);
    p.cancelled = (phase_ == VerificationPhase::Cancelled) ||
                  cancelRequested_.load(std::memory_order_relaxed);
    return p;
}

void VerificationJob::closeHandle() {
    handle_.reset();
}

bool VerificationJob::finishFileHash(bool isNro) {
    closeHandle();
    if (currentFileBytes_ != currentFileExpected_) {
        report_.hadIoError = true;
        report_.errorDetail = isNro ? "Short read while hashing gh3-nx.nro"
                                    : "Short read while hashing default.xex";
        phase_ = VerificationPhase::Completed;
        report_.state = Manager::classify(report_, manager_.manifest());
        return false;
    }
    std::string hex = Sha256::toHex(sha_.finish());
    if (isNro) {
        report_.nroHashed = true;
        report_.nroSha256 = hex;
        if (const KnownBuild* b = findBuildBySha256(manager_.manifest(), hex)) {
            report_.nroHashKnown = true;
            report_.verifiedBuildId = b->id;
            report_.versionSource = VersionSource::ManifestSha256;
            report_.nroSizeMatchesManifest = !b->hasExactSize || report_.nroSize == b->expectedSize;
        }
    } else {
        report_.xexHashed = true;
        report_.xexSha256 = hex;
        if (const KnownXexRevision* rev = findRevisionBySha256(manager_.manifest(), hex)) {
            if (rev->supported &&
                (rev->expectedSize == 0u || report_.xexSize == rev->expectedSize)) {
                report_.xexHashMatchesSupported = true;
                report_.xexSupported = true;
                report_.xexRevisionId = rev->id;
                report_.xexRevisionLabel = rev->label;
            }
        }
    }
    return true;
}

bool VerificationJob::step(size_t chunkBytes) {
    if (isDone()) return false;
    if (cancelRequested_.load(std::memory_order_relaxed)) {
        closeHandle();
        report_.wasCancelled = true;
        report_.verificationScope = VerificationScope::None;
        report_.state = Manager::classify(report_, manager_.manifest());
        phase_ = VerificationPhase::Cancelled;
        return false;
    }

    if (chunkBytes < 4096u) chunkBytes = 4096u;
    if (buffer_.size() < chunkBytes) buffer_.resize(chunkBytes);

    if (phase_ == VerificationPhase::Discovering) {
        report_ = manager_.discover(config_);
        if (report_.state != InstallState::Unverified) {
            // Already missing, incomplete, structurally corrupted, unsupported or errored.
            phase_ = VerificationPhase::Completed;
            return false;
        }
        bytesTotal_ = report_.nroSize + report_.xexSize;
        bytesDone_ = 0;

        FsError err = manager_.fs().openRead(report_.executablePath, handle_);
        if (err != FsError::Ok || !handle_) {
            report_.hadIoError = true;
            report_.lastFsError = err;
            report_.errorDetail = "Unable to open gh3-nx.nro for hashing";
            report_.state = Manager::classify(report_, manager_.manifest());
            phase_ = VerificationPhase::Completed;
            return false;
        }
        sha_.reset();
        currentFileBytes_ = 0;
        currentFileExpected_ = report_.nroSize;
        phase_ = VerificationPhase::HashingNro;
        return true;
    }

    if (phase_ == VerificationPhase::HashingNro || phase_ == VerificationPhase::HashingXex) {
        const bool isNro = (phase_ == VerificationPhase::HashingNro);
        size_t got = 0;
        FsError err = handle_->read(buffer_.data(), chunkBytes, got);
        if (err != FsError::Ok) {
            closeHandle();
            report_.hadIoError = true;
            report_.lastFsError = err;
            report_.errorDetail =
                isNro ? "Read error while hashing gh3-nx.nro"
                      : "Read error while hashing default.xex";
            report_.state = Manager::classify(report_, manager_.manifest());
            phase_ = VerificationPhase::Completed;
            return false;
        }
        if (got > 0) {
            if (got > currentFileExpected_ - currentFileBytes_) {
                closeHandle();
                report_.hadIoError = true;
                report_.errorDetail = "File grew during verification";
                report_.state = Manager::classify(report_, manager_.manifest());
                phase_ = VerificationPhase::Completed;
                return false;
            }
            sha_.update(buffer_.data(), got);
            currentFileBytes_ += got;
            bytesDone_ += got;
            return true;
        }
        // EOF reached
        if (!finishFileHash(isNro)) return false;

        if (isNro) {
            FsError xerr = manager_.fs().openRead(report_.xexPath, handle_);
            if (xerr != FsError::Ok || !handle_) {
                report_.hadIoError = true;
                report_.lastFsError = xerr;
                report_.errorDetail = "Unable to open default.xex for hashing";
                report_.state = Manager::classify(report_, manager_.manifest());
                phase_ = VerificationPhase::Completed;
                return false;
            }
            sha_.reset();
            currentFileBytes_ = 0;
            currentFileExpected_ = report_.xexSize;
            phase_ = VerificationPhase::HashingXex;
            return true;
        }

        // Move to core manifest DATA file size checks
        dataFileIndex_ = 0;
        report_.dataCoreFilesChecked = 0;
        report_.dataCoreFilesMatched = 0;
        report_.dataCoreFilesMissing = 0;
        report_.dataCoreFilesSizeMismatch = 0;
        phase_ = VerificationPhase::CheckingData;
        return true;
    }

    if (phase_ == VerificationPhase::CheckingData) {
        const auto& m = manager_.manifest();
        if (dataFileIndex_ < m.coreDataFileCount) {
            const auto& entry = m.coreDataFiles[dataFileIndex_++];
            std::string fullPath;
            if (!joinUnderRoot(report_.dataDirPath, entry.relPath, fullPath)) {
                report_.hadPathError = true;
                report_.errorDetail = "Invalid manifest path";
                report_.state = Manager::classify(report_, manager_.manifest());
                phase_ = VerificationPhase::Completed;
                return false;
            }
            ++report_.dataCoreFilesChecked;
            auto st = manager_.fs().stat(fullPath);
            if (st.error == FsError::NotFound) {
                ++report_.dataCoreFilesMissing;
            } else if (st.error != FsError::Ok) {
                report_.hadIoError = true;
                report_.lastFsError = st.error;
                report_.errorDetail = "Read error inspecting DATA file";
                report_.state = Manager::classify(report_, manager_.manifest());
                phase_ = VerificationPhase::Completed;
                return false;
            } else if (!st.isFile || st.size != entry.expectedSize) {
                ++report_.dataCoreFilesSizeMismatch;
            } else {
                ++report_.dataCoreFilesMatched;
            }
            return true;
        }
        report_.verificationScope = VerificationScope::CorePartial;
        report_.state = Manager::classify(report_, manager_.manifest());
        phase_ = VerificationPhase::Completed;
        return false;
    }

    phase_ = VerificationPhase::Completed;
    return false;
}

} // namespace install
