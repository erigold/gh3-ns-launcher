#pragma once
#include "install/manifest.hpp"
#include "install/paths.hpp"
#include "settings/storage.hpp"
#include "settings/toml.hpp"
#include <cstdint>
#include <string>

namespace settings {

inline constexpr const char* kDefaultConfigPath = "sdmc:/switch/gh3-nx/gh3.toml";
inline constexpr const char* kDefaultBackupDir = "sdmc:/switch/gh3-ns-launcher/backups";

enum class ControlMode {
    Controller,
    GuitarStrumming,
    GuitarTap,
};

enum class StrummingMode {
    Controller,
    JoyConMotion, // Blocked in stable 0.5.0-69d4437 (not implemented in port)
};

inline constexpr int kSensitivityMinPct = 50;
inline constexpr int kSensitivityDefaultPct = 100;
inline constexpr int kSensitivityMaxPct = 200;
inline constexpr int kSensitivityStepPct = 10;

enum class SettingsError {
    Ok,
    InvalidPath,
    NotFound,
    InvalidToml,
    IncompatibleCombination,
    UnsupportedFeature,
    ConflictingProviders,
    ExternalModification,
    InsufficientSpace,
    BackupFailed,
    WriteFailed,
    ReplaceFailedRolledBack,
    ReplaceFailedCritical,
    VerificationFailed,
    NoValidBackup,
    CorruptedBackup,
    AmbiguousRecovery,
    ProtectedSetting,
};

struct ControlSettings {
    ControlMode controlMode = ControlMode::Controller;
    bool motionWhammy = false;
    bool motionStarPower = false;
    int whammySensitivityPct = kSensitivityDefaultPct;
    int starPowerSensitivityPct = kSensitivityDefaultPct;
    bool whammySensitivityExplicit = false;
    bool starPowerSensitivityExplicit = false;
    StrummingMode strumming = StrummingMode::Controller;
    // Read-only language state unless crossLanguageSaves is verified.
    uint32_t languageId = 1; // 1=EN, 3=DE, 4=FR, 5=ES, 6=IT
    bool languageExplicit = false;

    bool operator==(const ControlSettings& o) const {
        return controlMode == o.controlMode && motionWhammy == o.motionWhammy &&
               motionStarPower == o.motionStarPower &&
               whammySensitivityPct == o.whammySensitivityPct &&
               starPowerSensitivityPct == o.starPowerSensitivityPct &&
               strumming == o.strumming && languageId == o.languageId;
    }
    bool operator!=(const ControlSettings& o) const { return !(*this == o); }
};

struct SettingsConfig {
    std::string installRoot = "sdmc:/switch/gh3-nx";
    std::string configPath = kDefaultConfigPath;
    std::string backupDir = kDefaultBackupDir;
    uint64_t minFreeSpaceBytes = 65536u;
    install::BuildCapabilities capabilities{};
};

struct RecoveryOutcome {
    bool hadPendingJournal = false;
    bool recovered = false;
    SettingsError error = SettingsError::Ok;
    std::string detail;
};

struct LoadOutcome {
    SettingsError error = SettingsError::Ok;
    ControlSettings current;
    std::string baselineSha256;
    bool hasValidBackup = false;
    std::string backupSha256;
    bool hadConflictingProviders = false;
    bool hadClampedSensitivity = false;
    RecoveryOutcome recovery;
    std::string detail;
};

struct ApplyOutcome {
    SettingsError error = SettingsError::Ok;
    std::string oldSha256;
    std::string newSha256;
    std::string backupSha256;
    bool rolledBack = false;
    std::string detail;
};

class SettingsManager {
public:
    explicit SettingsManager(const SettingsFs& fs, const SettingsConfig& config = {})
        : fs_(fs), config_(config) {}

    // Check and reconcile any interrupted transaction journal before reading/writing.
    RecoveryOutcome recoverIfNeeded() const;

    // Load gh3.toml, validate TOML syntax, read current control settings and read-only language.
    LoadOutcome load() const;

    // Pure validation of desired ControlSettings against active build capabilities.
    static SettingsError validateDesired(const ControlSettings& desired, std::string& outDetail,
                                         const install::BuildCapabilities& caps = {});

    void setCapabilities(const install::BuildCapabilities& caps) { config_.capabilities = caps; }
    const install::BuildCapabilities& capabilities() const { return config_.capabilities; }
    void setConfig(const SettingsConfig& config) { config_ = config; }
    void setInstallRoot(const std::string& root) {
        if (!install::isValidRootPath(root)) return;
        std::string norm = install::normalizeRootPath(root);
        config_.installRoot = norm;
        config_.configPath = norm + "/gh3.toml";
    }

    // Transactional apply: detect external modification, verify free space, create/verify
    // backup, write journal, stage & sync temp, replace safely, verify SHA-256, rollback on fault.
    ApplyOutcome apply(const ControlSettings& desired, const std::string& expectedBaselineSha256) const;

    // Restore the verified backup exactly. Optionally protect the configured language.
    ApplyOutcome restorePrevious(bool preserveLanguage = false) const;

    // Check whether a valid, SHA-256-verified backup currently exists.
    bool hasVerifiedBackup(std::string& outSha256) const;

    // Human-readable English language name and Multi5 language cycle helpers.
    static const char* languageName(uint32_t id);
    static bool isSupportedLanguage(uint32_t id);
    static uint32_t nextLanguage(uint32_t currentId, int delta = 1);

    // Control mode helpers (Controller, Guitar Strumming, Guitar Tap).
    static bool controlModeSupportsMotion(ControlMode mode);
    static ControlMode nextControlMode(ControlMode current, int delta, bool allowGuitarTap);
    static const char* controlModeTomlValue(ControlMode mode);

    // Motion sensitivity stepping and formatting helpers (50% .. 200%, default 100%).
    static bool isValidSensitivityPct(int pct);
    static int stepSensitivity(int currentPct, int delta);
    static std::string formatSensitivityToml(int pct);
    static std::string formatSensitivityLabel(int pct);

    const SettingsConfig& config() const { return config_; }

private:
    std::string tempPath() const { return config_.configPath + ".launcher.tmp"; }
    std::string backupFilePath() const { return config_.backupDir + "/gh3.toml.bak"; }
    std::string backupTempPath() const { return config_.backupDir + "/gh3.toml.bak.tmp"; }
    std::string backupMetaPath() const { return config_.backupDir + "/gh3.toml.bak.meta"; }
    std::string journalPath() const { return config_.backupDir + "/journal.txt"; }

    bool pathsSafe() const;
    static std::string sha256String(const std::string& data);
    SettingsError replaceTargetFromStaged(const std::string& stagedPath,
                                          const std::string& expectedNewSha,
                                          const std::string& backupPath,
                                          const std::string& expectedOldSha,
                                          bool& rolledBackOut,
                                          std::string& detailOut) const;

    const SettingsFs& fs_;
    SettingsConfig config_;
};

} // namespace settings
