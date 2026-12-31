#pragma once
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>

#ifndef GH3_LAUNCHER_VERSION
#define GH3_LAUNCHER_VERSION "1.0.2"
#endif

namespace update {

inline constexpr const char* kLauncherProductName = "GH3-NS Launcher";
inline constexpr const char* kLauncherVersion = GH3_LAUNCHER_VERSION;
inline constexpr const char* kOfficialInstallerUrl = "https://erigold.github.io/gh3-ns-installer/";
inline constexpr const char* kDefaultGh3ManifestUrl =
    "https://erigold.github.io/gh3-ns-installer/release/manifest.json";
inline constexpr const char* kDefaultLauncherManifestUrl =
    "https://erigold.github.io/gh3-ns-installer/release/launcher-manifest.json";

struct SemVer {
    uint32_t major = 0;
    uint32_t minor = 0;
    uint32_t patch = 0;
    std::string suffix; // optional pre-release/build tag after '-'
    bool valid = false;
};

inline bool parseSemVer(std::string_view raw, SemVer& out) {
    out = {};
    if (raw.empty()) return false;
    size_t i = 0;
    if (raw[0] == 'v' || raw[0] == 'V') ++i;
    uint32_t parts[3] = {0, 0, 0};
    for (int p = 0; p < 3; ++p) {
        if (i >= raw.size() || !std::isdigit(static_cast<unsigned char>(raw[i]))) return false;
        uint64_t val = 0;
        size_t digits = 0;
        while (i < raw.size() && std::isdigit(static_cast<unsigned char>(raw[i]))) {
            val = val * 10u + static_cast<uint64_t>(raw[i] - '0');
            if (val > 999999u) return false;
            ++i;
            ++digits;
        }
        if (digits == 0) return false;
        parts[p] = static_cast<uint32_t>(val);
        if (p < 2) {
            if (i >= raw.size() || raw[i] != '.') return false;
            ++i;
        }
    }
    if (i < raw.size()) {
        if (raw[i] != '-') return false;
        out.suffix = std::string(raw.substr(i + 1));
        if (out.suffix.empty()) return false;
    }
    out.major = parts[0];
    out.minor = parts[1];
    out.patch = parts[2];
    out.valid = true;
    return true;
}

// Returns -1 if a < b, 0 if equal, +1 if a > b.
// Note: a clean release (empty suffix) is considered newer than a suffixed prerelease
// of the same major.minor.patch; two distinct suffixes with equal numeric core compare 0
// unless exact string match differs (callers compare build IDs explicitly when needed).
inline int compareSemVer(const SemVer& a, const SemVer& b) {
    if (a.major != b.major) return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor) return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch) return a.patch < b.patch ? -1 : 1;
    if (a.suffix == b.suffix) return 0;
    if (a.suffix.empty() && !b.suffix.empty()) return 1;
    if (!a.suffix.empty() && b.suffix.empty()) return -1;
    return 0;
}

// GH3-NS appends the source revision or builder label to its NACP release version.
inline std::string_view gh3ReleaseVersion(std::string_view displayVersion) {
    const auto release = displayVersion.substr(0, displayVersion.find_first_of("-+"));
    SemVer version;
    return parseSemVer(release, version) ? release : std::string_view{};
}

inline bool isValidSha256Hex(std::string_view s) {
    if (s.size() != 64) return false;
    for (unsigned char c : s) {
        if (!std::isxdigit(c)) return false;
    }
    return true;
}

inline std::string toLowerHex(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

inline bool isSafeHttpsUrl(std::string_view url) {
    if (url.size() < 12 || url.size() > 1024) return false;
    if (url.compare(0, 8, "https://") != 0) return false;
    // Must have a host character immediately after https://
    if (url[8] == '/' || url[8] == ' ' || url[8] == '?') return false;
    for (unsigned char c : url) {
        if (c <= 0x20u || c >= 0x7fu) return false;
        if (c == '"' || c == '\'' || c == '<' || c == '>' || c == '\\') return false;
    }
    return true;
}

} // namespace update
