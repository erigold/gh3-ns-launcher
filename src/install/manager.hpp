#pragma once
#include "install/filesystem.hpp"
#include "install/manifest.hpp"
#include "install/paths.hpp"
#include "install/sha256.hpp"
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace install {

inline constexpr const char* kDefaultInstallRoot = "sdmc:/switch/gh3-nx";
inline constexpr const char* kDefaultSwitchRoot = "sdmc:/switch";

enum class InstallState {
    NotFound,
    Incomplete,
    Corrupted,
    Unsupported,
    VerificationError,
    Ready,
};

enum class VerificationPhase {
    Idle,
    Discovering,
    HashingXex,
    Completed,
    Cancelled,
};

enum class NroError {
    None,
    TooSmall,
    BadMagic,
    BadVersion,
    BadSegments,
    SizeMismatch,
    BadAssetBounds,
    ReadError,
};

enum class XexError {
    None,
    TooSmall,
    BadMagic,
    BadHeaders,
    ReadError,
};

struct CandidateInstall {
    std::string rootPath;
    bool hasNro = false;
    bool hasConfig = false;
    bool hasXex = false;
    bool hasDataDir = false;
};

struct DiscoveryConfig {
    std::string defaultRoot = kDefaultInstallRoot;
    std::string switchRoot = kDefaultSwitchRoot;
    size_t maxSwitchScanDirs = 64;
    size_t maxAlternatives = 16;
    bool scanAlternatives = true;
    std::string nroOverride;
    bool inspectControls = false;
};

struct InstallationReport {
    InstallState state = InstallState::NotFound;
    std::string rootPath;
    std::string executablePath;
    std::string configPath;
    std::string gameRootPath;
    std::string xexPath;
    std::string dataDirPath;
    std::string userRootPath;
    bool flatGameLayout = false;

    // 1. Existence / presence
    bool rootExists = false;
    bool nroExists = false;
    bool configExists = false;
    bool xexExists = false;
    bool gameDataDirExists = false;
    bool licensesExists = false;

    bool savesFound = false;
    unsigned saveProfileCount = 0;
    unsigned saveFileCount = 0;

    bool achievementsDirExists = false;
    bool achievementsFileExists = false;
    uint64_t achievementsSize = 0;

    bool customSongsDirExists = false;
    unsigned customSongPackages = 0;
    unsigned customSongDirsTotal = 0;

    bool mergedCatalogExists = false;
    bool mergedCatalogValid = false;

    bool freeSpaceKnown = false;
    uint64_t freeSpaceBytes = 0;

    // 2. Structural validity
    bool nroChecked = false;
    bool nroStructValid = false;
    uint64_t nroSize = 0;
    uint32_t nroCodeSize = 0;
    uint32_t nroReadOnlyOffset = 0;
    uint32_t nroReadOnlySize = 0;
    bool nroHasAsset = false;
    NroError nroError = NroError::None;
    std::string nroNacpName;
    std::string nroNacpVersion;

    bool xexChecked = false;
    bool xexStructValid = false;
    uint64_t xexSize = 0;
    uint32_t xexTitleId = 0;
    uint32_t xexMediaId = 0;
    uint32_t xexEntryPoint = 0;
    XexError xexError = XexError::None;

    bool configReadable = false;
    uint64_t configSize = 0;
    bool pathEscapeDetected = false;

    // 3. Compatibility
    std::string xexRevisionId;
    std::string xexRevisionLabel;
    bool xexSupported = false;
    bool xexKnownUnsupported = false;

    bool supportsControlSettings = false;
    BuildCapabilities controlCapabilities{};

    // Exact disc revision required by the port, independent of the NRO.
    bool xexHashed = false;
    std::string xexSha256;
    bool xexHashMatchesSupported = false;

    unsigned dataDirsChecked = 0;
    unsigned dataDirsPresent = 0;
    unsigned dataCoreFilesChecked = 0;
    unsigned dataCoreFilesMatched = 0;
    unsigned dataCoreFilesMissing = 0;
    unsigned dataCoreFilesSizeMismatch = 0;

    bool hadIoError = false;
    bool hadPathError = false;
    bool wasCancelled = false;
    FsError lastFsError = FsError::Ok;
    std::string errorDetail;

    std::vector<CandidateInstall> alternatives;
};

// NextLoad requires a valid local layout and the disc revision supported by GH3-NS.
inline bool isLaunchable(const InstallationReport& r) {
    return r.state == InstallState::Ready && r.nroExists && r.nroStructValid &&
           r.xexHashed && r.xexHashMatchesSupported &&
           !r.wasCancelled && isSafeExecutablePath(r.executablePath);
}

struct VerificationProgress {
    VerificationPhase phase = VerificationPhase::Idle;
    uint64_t bytesDone = 0;
    uint64_t bytesTotal = 0;
    bool cancelled = false;

    unsigned percent() const {
        if (phase == VerificationPhase::Completed) return 100;
        return bytesTotal == 0 ? 0 : static_cast<unsigned>((bytesDone * 99u) / bytesTotal);
    }
};

class Manager {
public:
    Manager(const ReadOnlyFs& fs, const Manifest& manifest = kDefaultManifest)
        : fs_(fs), manifest_(manifest) {}

    // Fast read-only discovery + structural header checks (no full SHA-256).
    InstallationReport discover(const DiscoveryConfig& config = {}) const;

    // Bounded alternative discovery (immediate children of switchRoot, depth 1).
    std::vector<CandidateInstall> discoverAlternatives(const DiscoveryConfig& config) const;

    // Validate NRO header, segments, and optional ASET/NACP bounds.
    static bool validateNroHeader(const ReadOnlyFs& fs,
                                  const std::string& path,
                                  uint64_t fileSize,
                                  InstallationReport& report);

    // Validate XEX2 header and extract title_id, media_id, entry_point.
    static bool validateXexHeader(const ReadOnlyFs& fs,
                                  const std::string& path,
                                  uint64_t fileSize,
                                  InstallationReport& report);

    // Compute final InstallState from the separated evidence fields.
    static InstallState classify(const InstallationReport& report);

    // Pure helper matching gh3-ns custom_songs IsDlTextPakName.
    static bool isDlTextPakName(std::string_view name);

    // Format bytes as human-readable string (e.g., "14.2 GiB", "62.7 MiB").
    static std::string formatBytes(uint64_t bytes);

    const ReadOnlyFs& fs() const { return fs_; }
    const Manifest& manifest() const { return manifest_; }

private:
    void inspectConfigOverrides(const std::string& root, InstallationReport& report) const;
    void inspectSavesAndAchievements(InstallationReport& report) const;
    void inspectCustomSongs(InstallationReport& report) const;
    void inspectDataDirs(InstallationReport& report) const;
    void inspectControlSettings(InstallationReport& report) const;

    const ReadOnlyFs& fs_;
    const Manifest& manifest_;
};

// Incremental, cancellable verification state machine (safe on main loop or worker thread).
class VerificationJob {
public:
    VerificationJob(const Manager& manager, const DiscoveryConfig& config = {});

    // Run one bounded chunk (default 64 KiB). Returns true while more work remains.
    bool step(size_t chunkBytes = 65536);

    // Request safe cancellation; closes open handles on next step or finish.
    void cancel();

    bool isDone() const;
    VerificationProgress progress() const;
    const InstallationReport& report() const { return report_; }

private:
    void finishFileHash();
    void closeHandle();

    const Manager& manager_;
    DiscoveryConfig config_;
    InstallationReport report_;
    std::atomic<bool> cancelRequested_{false};
    VerificationPhase phase_ = VerificationPhase::Idle;
    uint64_t bytesDone_ = 0;
    uint64_t bytesTotal_ = 0;
    std::unique_ptr<ReadHandle> handle_;
    Sha256 sha_;
    std::vector<uint8_t> buffer_;
};

} // namespace install
