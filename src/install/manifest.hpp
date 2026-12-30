#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace install {

struct BuildCapabilities {
    bool independentMotion = false;
    bool motionStrumming = false;
    bool crossLanguageSaves = false;
    bool motionSensitivity = false;
    bool guitarTap = false;
};

struct KnownBuild {
    const char* id;
    const char* sha256;
    uint64_t expectedSize;
    bool hasExactSize;
    BuildCapabilities caps{};
};

struct KnownXexRevision {
    const char* id;
    const char* label;
    uint32_t titleId;
    uint32_t mediaId;
    uint32_t entryPoint;
    uint64_t expectedSize;
    const char* sha256;
    bool supported;
};

struct CoreDataFile {
    const char* relPath;
    uint64_t expectedSize;
};

struct Manifest {
    const char* manifestVersion;
    const KnownBuild* builds;
    size_t buildCount;
    const KnownXexRevision* revisions;
    size_t revisionCount;
    const char* const* requiredDataDirs;
    size_t requiredDataDirCount;
    const CoreDataFile* coreDataFiles;
    size_t coreDataFileCount;
    uint64_t licensesSize;
    const char* licensesSha256;
};

// Trusted release manifest derived from gh3-ns-installer schema 1 (2026.12.29.1)
// and gh3-ns src/supported_dumps.h. Contains only metadata, sizes and digests.
inline constexpr KnownBuild kKnownBuilds[] = {
    {"0.7.0",
     "27975200e72f7b7598016e0472b4c96ebd21160b034dd1e2cf171ca9a6527358",
     65075254u,
     true,
     {true, false, true, true, true}},
    {"0.6.0",
     "234146193d5708a07f863a7abaa740578b7a5b598591b9dc0f7540b0fac53598",
     65853494u,
     true,
     {true, false, true, true, true}},
    {"0.5.0-p821-guitar-tap",
     "acfedc28a755876252c47a1e878d123225d88ed4f81171196abf512e93a810e4",
     65853494u,
     true,
     {true, false, true, true, true}},
    {"0.5.0-p82-controls",
     "a30e6348bbef9644d0487fad23c78f3e7aa8973412759e718f66bff9e478c5f2",
     65845302u,
     true,
     {true, false, true, true, false}},
    {"0.5.0-p81-cache-prep",
     "15fb8e5b5ee90c3eeeee78761e35dd0e0c6be616f25b7511730a0123eac1b22d",
     65837110u,
     true,
     {true, false, true, false, false}},
    {"0.5.0-69d4437",
     "cdc70107d79b70643365ddf0d8527a2b7cbca4c5e99371ada88fcbad76d976d7",
     65734710u,
     true,
     {false, false, false, false, false}},
    {"0.5.0-p7-achievements",
     "47e6093d28967d78a88d12fc556ab1b6030db69a65afc0b03e17b1f596e40aff",
     65816630u,
     true,
     {true, false, true, false, false}},
    {"0.5.0-p42-candidate",
     "dc79da7ac75c077b1660308942058119b90fc546ded86e10cd889f6832ac73fb",
     65763382u,
     true,
     {true, false, true, false, false}},
    {"0.5.0-p41-indep-motion",
     "52f419aac46810df64950f66952ffee953f11e7b594bc6244684b753d3a177ed",
     65738806u,
     true,
     {true, false, false, false, false}},
    {"0.5.0-p41-save-compat",
     "82dd79d9a5acacbbda58b0eb4f51739082bab6303eb37d45ec267836979754f1",
     65759286u,
     true,
     {false, false, true, false, false}},
    {"0.5.0-a2d52a3",
     "2eefc6099493c88182e77ff4fb2f1a5a4a2582f592d14b6420600233da521c4a",
     65706038u,
     true,
     {false, false, false, false, false}},
    {"0.5.0-78d777e",
     "3c562b4a471c0d83c4c97c0c62307abe9cc29cebd2f902ed48ed680c46732efd",
     65599542u,
     true,
     {false, false, false, false, false}},
    {"0.5.0-d6-bf-fix",
     "47410300c796692f392dab8f709faba0f9281b2b819320cb3c2e93e0ea6acedd",
     0u,
     false,
     {false, false, false, false, false}},
    {"0.5.0-docker",
     "d26d88a6fcd3f86292d6a6a8ccb81f4dbacd3fb8e7198f03c118eb433901465f",
     0u,
     false,
     {false, false, false, false, false}},
    {"0.5.0-win64",
     "ba3b1ddb0a8220818bb7a3049ec0cf4a77e1a5d7c04081f58fdd100bfe6a0410",
     0u,
     false,
     {false, false, false, false, false}},
};

inline constexpr KnownXexRevision kKnownRevisions[] = {
    {"x360-multi5",
     "Multi5",
     0x415607F7u,
     0x2C5FAD73u,
     0x82136950u,
     10858496u,
     "dd2ca1ab1452c69d06484653fac43d5b3efe5c4bfa87655bf8dddfa6429b873e",
     true},
    {"x360-usa-rev1",
     "USA Rev 1",
     0x415607F7u,
     0x43048167u,
     0x82136AC8u,
     0u,
     "",
     false},
};

inline constexpr const char* kRequiredDataDirs[] = {
    "ANIMS",
    "COMPRESSED",
    "COMPRESSED/PAK",
    "COMPRESSED/SONGS",
    "COMPRESSED/ZONES",
    "FXFILES",
    "MEMCARD",
    "MOVIES",
    "MUSIC",
    "SCRIPTS",
    "STREAMS",
};

// Core structural files from x360-multi5.inventory.json (partial DATA check).
inline constexpr CoreDataFile kCoreDataFiles[] = {
    {"COMPRESSED/PAK/qb.pak.xen", 7043u},
    {"COMPRESSED/PAK/qb.pab.xen", 1186814u},
    {"COMPRESSED/ZONES/global.pak.xen", 8719u},
    {"COMPRESSED/ZONES/global.pab.xen", 19068023u},
    {"FXFILES/MaterialLibrary.bin.xen", 7617008u},
    {"SCRIPTS/ENGINE/engine_params.qb.xen", 1640u},
    {"STREAMS/streamall.dat.xen", 7348u},
    {"STREAMS/streamall.fsb.xen", 71509360u},
};

inline constexpr Manifest kDefaultManifest = {
    "2026.12.29.1",
    kKnownBuilds,
    sizeof(kKnownBuilds) / sizeof(kKnownBuilds[0]),
    kKnownRevisions,
    sizeof(kKnownRevisions) / sizeof(kKnownRevisions[0]),
    kRequiredDataDirs,
    sizeof(kRequiredDataDirs) / sizeof(kRequiredDataDirs[0]),
    kCoreDataFiles,
    sizeof(kCoreDataFiles) / sizeof(kCoreDataFiles[0]),
    63157u,
    "6f64e9a8005f52b30cfe4c71deb4699ccff0b31b150166072b0f9013a0eb62c5",
};

inline const KnownBuild* findBuildBySha256(const Manifest& m, std::string_view sha) {
    for (size_t i = 0; i < m.buildCount; ++i) {
        if (sha == m.builds[i].sha256) return &m.builds[i];
    }
    return nullptr;
}

inline BuildCapabilities capabilitiesForVerifiedSha256(const Manifest& m, std::string_view sha) {
    if (sha.empty()) return {};
    if (const auto* b = findBuildBySha256(m, sha)) return b->caps;
    return {};
}

inline const KnownXexRevision* findRevisionByHeader(const Manifest& m,
                                                    uint32_t titleId,
                                                    uint32_t mediaId,
                                                    uint32_t entryPoint) {
    for (size_t i = 0; i < m.revisionCount; ++i) {
        const auto& r = m.revisions[i];
        if (r.titleId == titleId && r.mediaId == mediaId && r.entryPoint == entryPoint) return &r;
    }
    return nullptr;
}

inline const KnownXexRevision* findRevisionBySha256(const Manifest& m, std::string_view sha) {
    for (size_t i = 0; i < m.revisionCount; ++i) {
        if (m.revisions[i].sha256[0] != '\0' && sha == m.revisions[i].sha256) return &m.revisions[i];
    }
    return nullptr;
}

} // namespace install
