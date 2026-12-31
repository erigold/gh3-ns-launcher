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
    const KnownXexRevision* revisions;
    size_t revisionCount;
    const char* const* requiredDataDirs;
    size_t requiredDataDirCount;
    const CoreDataFile* coreDataFiles;
    size_t coreDataFileCount;
    uint64_t licensesSize;
    const char* licensesSha256;
};

// Trusted release manifest derived from gh3-ns-installer schema 1 (2026.12.30.1)
// and gh3-ns src/supported_dumps.h. Contains only metadata, sizes and digests.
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
    "2026.12.30.1",
    kKnownRevisions,
    sizeof(kKnownRevisions) / sizeof(kKnownRevisions[0]),
    kRequiredDataDirs,
    sizeof(kRequiredDataDirs) / sizeof(kRequiredDataDirs[0]),
    kCoreDataFiles,
    sizeof(kCoreDataFiles) / sizeof(kCoreDataFiles[0]),
    63157u,
    "6f64e9a8005f52b30cfe4c71deb4699ccff0b31b150166072b0f9013a0eb62c5",
};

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
