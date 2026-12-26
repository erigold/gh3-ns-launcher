#pragma once
#include "install/filesystem.hpp"
#include "install/manager.hpp"
#include "update/http_client.hpp"
#include "update/version.hpp"
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

namespace update {

enum class UpdateStatus {
    Idle,
    UpToDate,
    UpdateAvailable,
    UnknownInstalledVersion,
    UnableToCheck,
    UpdateUnavailable,
    IncompatibleUpdate,
};

enum class InstallPhase {
    Idle,
    Checking,
    Downloading,
    Verifying,
    BackingUp,
    Installing,
    Completed,
    Cancelled,
    Failed,
};

enum class UpdateError {
    None,
    NotAvailable,
    InvalidSelfPath,
    InvalidManifest,
    IncompatibleArtifact,
    InsufficientSpace,
    DownloadFailed,
    DnsError,
    TlsError,
    Timeout,
    Cancelled,
    SizeMismatch,
    Sha256Mismatch,
    InvalidNro,
    WrongProduct,
    BackupFailed,
    WriteFailed,
    ReplaceFailedPreserved,
    ReplaceFailedRolledBack,
    ReplaceFailedNeedsRecovery,
};

struct LauncherManifest {
    int schema = 0;
    std::string product;
    std::string version;
    std::string url;
    uint64_t size = 0;
    std::string sha256;
    std::string notes;
    std::string minLauncherVersion;
    std::string minHosVersion;
};

struct Gh3ManifestInfo {
    int schema = 0;
    std::string manifestVersion;
    bool publicBinariesAuthorized = false;
    std::string distributionNote;
    std::string latestBuildId;
    std::string latestNroSha256;
    uint64_t latestNroSize = 0;
    std::string releaseNotes;
    std::vector<std::string> knownOlderHashes;
    std::vector<std::pair<std::string, std::string>> knownInstallations;
};

struct ComponentUpdateInfo {
    std::string installedVersion;
    std::string installedSha256;
    std::string latestVersion;
    std::string releaseNotes;
    std::string statusDetail;
    std::string installerUrl;
    UpdateStatus status = UpdateStatus::Idle;
    UpdateError error = UpdateError::None;
    bool directInstallSupported = false;
    bool requiresInstaller = false;
    LauncherManifest launcherManifest{};
};

struct CheckReport {
    bool checked = false;
    ComponentUpdateInfo gh3{};
    ComponentUpdateInfo launcher{};
    uint64_t checkDurationMs = 0;
};

struct ProgressInfo {
    InstallPhase phase = InstallPhase::Idle;
    uint64_t bytesDownloaded = 0;
    uint64_t bytesTotal = 0;
    unsigned percent() const {
        if (bytesTotal == 0) return 0;
        uint64_t p = (bytesDownloaded * 100u) / bytesTotal;
        return p > 100u ? 100u : static_cast<unsigned>(p);
    }
};

struct InstallResult {
    bool ok = false;
    bool restartReady = false;
    bool rolledBack = false;
    UpdateError error = UpdateError::None;
    std::string installedVersion;
    std::string installedSha256;
    std::string backupPath;
    std::string backupSha256;
    std::string detail;
    uint64_t bytesDownloaded = 0;
    uint64_t downloadMs = 0;
    uint64_t verifyMs = 0;
    uint64_t installMs = 0;
};

struct RecoveryResult {
    bool cleanedTemp = false;
    bool restoredFromBackup = false;
    bool failed = false;
    std::string detail;
};

struct UpdateConfig {
    std::string gh3ManifestUrl = kDefaultGh3ManifestUrl;
    std::string launcherManifestUrl = kDefaultLauncherManifestUrl;
    std::string installedLauncherVersion = kLauncherVersion;
    std::string selfNroPath;
    std::string runningHosVersion; // Optional e.g. "18.1.0"
};

// Minimal filesystem abstraction for self-update + fault injection in host tests.
struct UpdateFs {
    virtual ~UpdateFs() = default;
    virtual bool exists(const std::string& path) const = 0;
    virtual install::FsError fileSize(const std::string& path, uint64_t& outSize) const = 0;
    virtual install::FsError freeSpace(const std::string& dirPath, uint64_t& outBytes) const = 0;
    virtual install::FsError readSmallText(const std::string& path, std::string& out) const = 0;
    virtual install::FsError writeSmallTextAndSync(const std::string& path,
                                                   const std::string& text) const = 0;
    virtual install::FsError copyFileAndSync(const std::string& src,
                                             const std::string& dst) const = 0;
    virtual install::FsError renameFile(const std::string& from, const std::string& to) const = 0;
    virtual install::FsError removeFile(const std::string& path) const = 0;
    virtual install::FsError hashFileSha256(const std::string& path,
                                            std::string& outHex,
                                            uint64_t& outBytes,
                                            const std::atomic<bool>* cancel = nullptr) const = 0;
    virtual bool validateNroIdentity(const std::string& path,
                                     uint64_t fileSize,
                                     std::string& outNacpName,
                                     std::string& outNacpVersion) const = 0;
};

class PosixUpdateFs final : public UpdateFs {
public:
    bool exists(const std::string& path) const override;
    install::FsError fileSize(const std::string& path, uint64_t& outSize) const override;
    install::FsError freeSpace(const std::string& dirPath, uint64_t& outBytes) const override;
    install::FsError readSmallText(const std::string& path, std::string& out) const override;
    install::FsError writeSmallTextAndSync(const std::string& path,
                                           const std::string& text) const override;
    install::FsError copyFileAndSync(const std::string& src, const std::string& dst) const override;
    install::FsError renameFile(const std::string& from, const std::string& to) const override;
    install::FsError removeFile(const std::string& path) const override;
    install::FsError hashFileSha256(const std::string& path,
                                    std::string& outHex,
                                    uint64_t& outBytes,
                                    const std::atomic<bool>* cancel = nullptr) const override;
    bool validateNroIdentity(const std::string& path,
                             uint64_t fileSize,
                             std::string& outNacpName,
                             std::string& outNacpVersion) const override;
};

using ProgressCallback = std::function<void(const ProgressInfo&)>;

class UpdateManager {
public:
    static constexpr uint64_t kMinNroBytes = 4096u;
    static constexpr uint64_t kMaxLauncherNroBytes = 64u * 1024u * 1024u;
    static constexpr uint64_t kFreeSpaceSafetyMargin = 4u * 1024u * 1024u;
    static constexpr size_t kMaxManifestBytes = 128u * 1024u;

    UpdateManager(HttpClient& http, const UpdateFs& fs);

    void setConfig(const UpdateConfig& cfg) { cfg_ = cfg; }
    const UpdateConfig& config() const { return cfg_; }

    static bool parseLauncherManifest(std::string_view jsonText, LauncherManifest& out);
    static bool parseGh3Manifest(std::string_view jsonText, Gh3ManifestInfo& out);

    static std::string parentDir(const std::string& path);
    static std::string tempDownloadPath(const std::string& selfPath);
    static std::string backupPath(const std::string& selfPath);
    static std::string backupTempPath(const std::string& selfPath);
    static std::string backupShaPath(const std::string& selfPath);

    static const char* statusLabel(UpdateStatus st);
    static const char* errorLabel(UpdateError err);

    RecoveryResult recoverIfNeeded(const std::string& selfPath) const;

    CheckReport checkForUpdates(const install::InstallationReport* installReport,
                                const std::atomic<bool>* cancel = nullptr);

    InstallResult downloadAndInstallLauncher(const ComponentUpdateInfo& launcherInfo,
                                             const std::atomic<bool>* cancel = nullptr,
                                             ProgressCallback onProgress = nullptr);

private:
    HttpClient& http_;
    const UpdateFs& fs_;
    UpdateConfig cfg_{};
};

} // namespace update
