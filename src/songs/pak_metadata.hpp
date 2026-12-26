#pragma once
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace songs {

struct PakMetadata {
    bool valid = false;
    uint32_t songChecksum = 0;
    std::string songId;
    std::string title;
    std::string artist;
    std::string year;
    bool hasTitle = false;
    bool hasArtist = false;
    bool hasYear = false;
};

inline uint32_t qbKeyCrc(std::string_view s) {
    static const std::array<uint32_t, 256> table = []() {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) {
                c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            }
            t[i] = c;
        }
        return t;
    }();
    uint32_t crc = 0xFFFFFFFFu;
    for (unsigned char ch : s) {
        unsigned char lo = static_cast<unsigned char>(std::tolower(ch));
        crc = table[(crc ^ lo) & 0xFFu] ^ (crc >> 8);
    }
    return crc;
}

namespace detail {

inline uint32_t rdBe32(const uint8_t *p) {
    return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

inline std::string utf16BeToUtf8(const uint8_t *data, size_t byteLen) {
    std::string out;
    out.reserve(byteLen / 2);
    for (size_t i = 0; i + 1 < byteLen; i += 2) {
        uint16_t cp = static_cast<uint16_t>((static_cast<uint16_t>(data[i]) << 8) | data[i + 1]);
        if (cp == 0) break;
        if (cp < 0x80u) {
            if (cp >= 0x20u && cp != 0x7Fu) out.push_back(static_cast<char>(cp));
        } else if (cp < 0x800u) {
            out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else {
            out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        }
    }
    return out;
}

inline std::string sanitizeAscii(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (unsigned char c : raw) {
        if (c == 0) break;
        if (c >= 0x20u && c != 0x7Fu) out.push_back(static_cast<char>(c));
    }
    return out;
}

inline std::string trimYear(std::string s) {
    size_t start = 0;
    while (start < s.size() && (s[start] == ' ' || s[start] == ',' || s[start] == '\t')) ++start;
    size_t end = s.size();
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == ',' || s[end - 1] == '\t')) --end;
    return s.substr(start, end - start);
}

inline bool readCStr(const uint8_t *data, size_t end, size_t &pos, std::string &out) {
    out.clear();
    size_t start = pos;
    while (pos < end && pos - start < 256 && data[pos] != 0) ++pos;
    if (pos >= end || data[pos] != 0) return false;
    out = sanitizeAscii(std::string_view(reinterpret_cast<const char *>(data + start), pos - start));
    ++pos;
    while (pos % 4 != 0 && pos < end) ++pos;
    return true;
}

inline bool readWStrBe(const uint8_t *data, size_t end, size_t &pos, std::string &out) {
    out.clear();
    size_t start = pos;
    while (pos + 1 < end && pos - start < 512) {
        if (data[pos] == 0 && data[pos + 1] == 0) {
            out = utf16BeToUtf8(data + start, pos - start);
            pos += 2;
            while (pos % 4 != 0 && pos < end) ++pos;
            return true;
        }
        pos += 2;
    }
    return false;
}

// Parse a single GH3 song struct (inside download_songlist_props) extracting title/artist/year/name.
inline bool parseSongPropsStruct(const uint8_t *data, size_t end, size_t structOff,
                                 PakMetadata &out) {
    if (structOff + 8 > end) return false;
    if (data[structOff] != 0x00 || data[structOff + 1] != 0x00 ||
        data[structOff + 2] != 0x01 || data[structOff + 3] != 0x00) {
        return false;
    }
    const uint32_t kTitle = qbKeyCrc("title");
    const uint32_t kArtist = qbKeyCrc("artist");
    const uint32_t kYear = qbKeyCrc("year");
    const uint32_t kName = qbKeyCrc("name");

    uint32_t nextOff = rdBe32(data + structOff + 4);
    int guard = 0;
    while (nextOff != 0 && guard++ < 256) {
        if (nextOff + 16 > end) return false;
        const uint8_t *item = data + nextOff;
        if (item[0] != 0x00 || (item[1] & 0x80u) == 0) return false;
        uint8_t itype = static_cast<uint8_t>(item[1] & 0x7Fu);
        uint32_t key = rdBe32(item + 4);
        uint32_t v1 = rdBe32(item + 8);
        uint32_t nxt = rdBe32(item + 12);

        if (itype == 0x03u) { // kTypeString (offset in v1)
            size_t p = v1;
            std::string s;
            if (p < end && readCStr(data, end, p, s) && !s.empty()) {
                if (key == kName && out.songId.empty()) out.songId = s;
                else if (key == kTitle && !out.hasTitle) { out.title = s; out.hasTitle = true; }
                else if (key == kArtist && !out.hasArtist) { out.artist = s; out.hasArtist = true; }
                else if (key == kYear && !out.hasYear) {
                    std::string y = trimYear(s);
                    if (!y.empty()) { out.year = y; out.hasYear = true; }
                }
            }
        } else if (itype == 0x04u) { // kTypeStringW (UTF-16BE offset in v1)
            size_t p = v1;
            std::string s;
            if (p < end && readWStrBe(data, end, p, s) && !s.empty()) {
                if (key == kTitle) { out.title = s; out.hasTitle = true; }
                else if (key == kArtist) { out.artist = s; out.hasArtist = true; }
                else if (key == kYear) {
                    std::string y = trimYear(s);
                    if (!y.empty()) { out.year = y; out.hasYear = true; }
                }
            }
        }
        if (nxt != 0 && nxt <= nextOff) return false; // prevent cycles
        nextOff = nxt;
    }
    return true;
}

} // namespace detail

inline bool extractFirstQbFromPak(const uint8_t *pak, size_t size,
                                  const uint8_t *&outQb, size_t &outQbSize) {
    outQb = nullptr;
    outQbSize = 0;
    if (!pak || size < 32) return false;
    const uint32_t kExtQb = qbKeyCrc(".qb");
    const uint32_t kExtLast = qbKeyCrc(".last");
    constexpr uint32_t kExtLastAlt = 0xB524565Fu;

    size_t off = 0;
    int guard = 0;
    while (off + 32 <= size && guard++ < 512) {
        uint32_t ext = detail::rdBe32(pak + off + 0);
        uint32_t relOff = detail::rdBe32(pak + off + 4);
        uint32_t entrySize = detail::rdBe32(pak + off + 8);
        uint32_t flags = detail::rdBe32(pak + off + 28);
        if (ext == kExtLast || ext == kExtLastAlt) break;
        if (ext == kExtQb) {
            uint64_t absOff = static_cast<uint64_t>(off) + static_cast<uint64_t>(relOff);
            if (absOff <= size && entrySize <= size - absOff && entrySize >= 28) {
                outQb = pak + absOff;
                outQbSize = entrySize;
                return true;
            }
            return false;
        }
        size_t stride = (flags & 0x20u) ? 192u : 32u;
        off += stride;
    }
    return false;
}

// Validate basic Neversoft PAK container header (used for *_song.pak.xen and dl*.pak.xen).
inline bool isValidPakContainer(const uint8_t *pak, size_t size) {
    const uint8_t *qb = nullptr;
    size_t qbSize = 0;
    if (!extractFirstQbFromPak(pak, size, qb, qbSize)) return false;
    if (qbSize < 28) return false;
    uint32_t fsize = detail::rdBe32(qb + 4);
    return fsize >= 28 && fsize <= qbSize;
}

inline PakMetadata parseSongMetadataFromPak(const uint8_t *pak, size_t size) {
    PakMetadata out;
    const uint8_t *qb = nullptr;
    size_t qbSize = 0;
    if (!extractFirstQbFromPak(pak, size, qb, qbSize)) return out;
    if (qbSize < 28) return out;
    uint32_t fsize = detail::rdBe32(qb + 4);
    if (fsize < 28 || fsize > qbSize) return out;

    const uint32_t kTargetProps = qbKeyCrc("download_songlist_props");
    // Scan section headers cleanly: each section starts at a 4-byte-aligned offset with
    // [0x00, 0x20, stype, 0x00] followed by [item_key, file_id, p1, reserved].
    // For kTypeStruct (0x0A), p1 points directly to the struct header [0x00, 0x00, 0x01, 0x00].
    for (size_t pos = 28; pos + 20 <= fsize; pos += 4) {
        if (qb[pos] != 0x00 || qb[pos + 1] != 0x20 || qb[pos + 2] != 0x0Au || qb[pos + 3] != 0x00) {
            continue;
        }
        uint32_t itemKey = detail::rdBe32(qb + pos + 4);
        if (itemKey != kTargetProps) continue;
        uint32_t structOff = detail::rdBe32(qb + pos + 12);
        if (structOff + 8 > fsize) continue;
        if (qb[structOff] != 0x00 || qb[structOff + 1] != 0x00 ||
            qb[structOff + 2] != 0x01 || qb[structOff + 3] != 0x00) {
            continue;
        }
        // Enter the first song sub-struct inside download_songlist_props
        uint32_t itemOff = detail::rdBe32(qb + structOff + 4);
        int guard = 0;
        while (itemOff != 0 && itemOff + 16 <= fsize && guard++ < 64) {
            const uint8_t *it = qb + itemOff;
            if (it[0] != 0x00 || (it[1] & 0x80u) == 0) break;
            uint8_t itype = static_cast<uint8_t>(it[1] & 0x7Fu);
            uint32_t key = detail::rdBe32(it + 4);
            uint32_t v1 = detail::rdBe32(it + 8);
            uint32_t nxt = detail::rdBe32(it + 12);
            if (itype == 0x0Au) { // kTypeStruct = song props struct
                out.songChecksum = key;
                if (detail::parseSongPropsStruct(qb, fsize, v1, out)) {
                    out.valid = true;
                    return out;
                }
            }
            if (nxt != 0 && nxt <= itemOff) break;
            itemOff = nxt;
        }
    }
    return out;
}

} // namespace songs
