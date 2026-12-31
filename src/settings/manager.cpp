#include "settings/manager.hpp"
#include "install/paths.hpp"
#include "install/sha256.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

namespace settings {
namespace {

std::map<std::string, std::string> parseKeyValueLines(const std::string& text) {
    std::map<std::string, std::string> kv;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        std::string line = (nl == std::string::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
        pos = (nl == std::string::npos) ? text.size() : nl + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        kv[line.substr(0, eq)] = line.substr(eq + 1);
    }
    return kv;
}

std::string buildJournalText(const char* state,
                             const std::string& oldSha,
                             const std::string& newSha,
                             const std::string& target,
                             const std::string& backup) {
    std::string out;
    out += "version=1\n";
    out += std::string("state=") + state + "\n";
    out += "old_sha256=" + oldSha + "\n";
    out += "new_sha256=" + newSha + "\n";
    out += "target=" + target + "\n";
    out += "backup=" + backup + "\n";
    return out;
}

std::string buildBackupMeta(const std::string& sha, size_t sizeBytes) {
    return "version=1\nsha256=" + sha + "\nbytes=" + std::to_string(sizeBytes) + "\n";
}

bool readRootBool(const TomlDocument& doc, std::string_view key, bool defaultVal, bool& typeOk) {
    const auto* e = doc.findRoot(key);
    if (!e) return defaultVal;
    if (e->value.type != TomlType::Bool) {
        typeOk = false;
        return defaultVal;
    }
    return e->value.boolVal;
}

std::string readRootString(const TomlDocument& doc, std::string_view key, bool& typeOk) {
    const auto* e = doc.findRoot(key);
    if (!e) return "";
    if (e->value.type != TomlType::String) {
        typeOk = false;
        return "";
    }
    return e->value.strVal;
}

bool readLanguage(const TomlDocument& doc, uint32_t& id, bool& explicitOut) {
    const auto* lang = doc.findRoot("user_language");
    explicitOut = lang != nullptr;
    if (!lang) {
        id = 1;
        return true;
    }
    if (lang->value.type != TomlType::Int || lang->value.intVal < 0 || lang->value.intVal > 255)
        return false;
    id = static_cast<uint32_t>(lang->value.intVal);
    return true;
}

int readRootSensitivityPct(const TomlDocument& doc,
                           std::string_view key,
                           bool& explicitOut,
                           bool& clampedOut,
                           bool& typeOk) {
    explicitOut = false;
    const auto* e = doc.findRoot(key);
    if (!e) return kSensitivityDefaultPct;
    explicitOut = true;
    double raw = 1.0;
    if (e->value.type == TomlType::Float) {
        raw = e->value.floatVal;
    } else if (e->value.type == TomlType::Int) {
        raw = static_cast<double>(e->value.intVal);
    } else {
        typeOk = false;
        return kSensitivityDefaultPct;
    }
    if (!std::isfinite(raw) || raw <= 0.0) {
        clampedOut = true;
        return kSensitivityDefaultPct;
    }
    int pct = static_cast<int>(std::lround(raw * 100.0));
    if (pct < kSensitivityMinPct) {
        clampedOut = true;
        return kSensitivityMinPct;
    }
    if (pct > kSensitivityMaxPct) {
        clampedOut = true;
        return kSensitivityMaxPct;
    }
    return pct;
}

} // namespace

std::string SettingsManager::sha256String(const std::string& data) {
    install::Sha256 h;
    if (!data.empty()) {
        h.update(reinterpret_cast<const uint8_t*>(data.data()), data.size());
    }
    return install::Sha256::toHex(h.finish());
}

const char* SettingsManager::languageName(uint32_t id) {
    switch (id) {
    case 1: return "English";
    case 3: return "German";
    case 4: return "French";
    case 5: return "Spanish";
    case 6: return "Italian";
    default: return "Unknown";
    }
}

bool SettingsManager::isSupportedLanguage(uint32_t id) {
    return id == 1 || id == 3 || id == 4 || id == 5 || id == 6;
}

uint32_t SettingsManager::nextLanguage(uint32_t currentId, int delta) {
    static constexpr uint32_t kLangs[5] = {1, 3, 4, 5, 6};
    int idx = 0;
    for (int i = 0; i < 5; ++i) {
        if (kLangs[i] == currentId) {
            idx = i;
            break;
        }
    }
    int step = delta < 0 ? -1 : 1;
    return kLangs[(idx + step + 5) % 5];
}

bool SettingsManager::controlModeSupportsMotion(ControlMode mode) {
    return mode == ControlMode::GuitarStrumming || mode == ControlMode::GuitarTap;
}

ControlMode SettingsManager::nextControlMode(ControlMode current, int delta, bool allowGuitarTap) {
    if (!allowGuitarTap) {
        return current == ControlMode::Controller ? ControlMode::GuitarStrumming
                                                  : ControlMode::Controller;
    }
    static constexpr ControlMode kModes[3] = {
        ControlMode::Controller,
        ControlMode::GuitarStrumming,
        ControlMode::GuitarTap,
    };
    int idx = 0;
    for (int i = 0; i < 3; ++i) {
        if (kModes[i] == current) {
            idx = i;
            break;
        }
    }
    int step = delta < 0 ? -1 : 1;
    return kModes[(idx + step + 3) % 3];
}

const char* SettingsManager::controlModeTomlValue(ControlMode mode) {
    switch (mode) {
    case ControlMode::GuitarStrumming: return "\"guitar_strumming\"";
    case ControlMode::GuitarTap: return "\"guitar_tap\"";
    case ControlMode::Controller:
    default: return "\"controller\"";
    }
}

bool SettingsManager::isValidSensitivityPct(int pct) {
    return pct >= kSensitivityMinPct && pct <= kSensitivityMaxPct;
}

int SettingsManager::stepSensitivity(int currentPct, int delta) {
    int step = delta < 0 ? -kSensitivityStepPct : kSensitivityStepPct;
    return std::clamp(currentPct + step, kSensitivityMinPct, kSensitivityMaxPct);
}

std::string SettingsManager::formatSensitivityToml(int pct) {
    int safe = std::clamp(pct, kSensitivityMinPct, kSensitivityMaxPct);
    char buf[16];
    std::snprintf(buf, sizeof buf, "%.2f", static_cast<double>(safe) / 100.0);
    return buf;
}

std::string SettingsManager::formatSensitivityLabel(int pct) {
    int safe = std::clamp(pct, kSensitivityMinPct, kSensitivityMaxPct);
    if (safe == kSensitivityDefaultPct) return "100% (Default)";
    if (safe <= 60) return std::to_string(safe) + "% (Low)";
    if (safe >= 180) return std::to_string(safe) + "% (Max)";
    if (safe >= 140) return std::to_string(safe) + "% (High)";
    return std::to_string(safe) + "%";
}

bool SettingsManager::pathsSafe() const {
    if (!install::isValidRootPath(config_.installRoot)) return false;
    if (!install::isValidRootPath(config_.backupDir)) return false;
    if (!install::isContainedInRoot(config_.installRoot, config_.configPath)) return false;
    if (install::isContainedInRoot(config_.installRoot, config_.backupDir)) return false;
    return true;
}

SettingsError SettingsManager::validateDesired(const ControlSettings& desired,
                                               std::string& outDetail,
                                               const install::BuildCapabilities& caps) {
    if (desired.strumming == StrummingMode::JoyConMotion && !caps.motionStrumming) {
        outDetail = "Joy-Con motion strumming is not validated for the selected GH3-NS build";
        return SettingsError::UnsupportedFeature;
    }
    if (desired.controlMode == ControlMode::GuitarTap && !caps.guitarTap) {
        outDetail = "Guitar Tap mode requires a verified Phase 8.2.1+ GH3-NS build";
        return SettingsError::UnsupportedFeature;
    }
    if (desired.controlMode == ControlMode::Controller &&
        (desired.motionWhammy || desired.motionStarPower)) {
        outDetail = "Motion Whammy and Star Power require Guitar Strumming or Guitar Tap mode";
        return SettingsError::IncompatibleCombination;
    }
    if (!caps.independentMotion && desired.motionWhammy != desired.motionStarPower) {
        outDetail = "Selected build couples Motion Whammy and Motion Star Power; toggle both together";
        return SettingsError::IncompatibleCombination;
    }
    if (!isValidSensitivityPct(desired.whammySensitivityPct) ||
        !isValidSensitivityPct(desired.starPowerSensitivityPct)) {
        outDetail = "Motion sensitivity out of safe range (50% .. 200%)";
        return SettingsError::IncompatibleCombination;
    }
    if (caps.crossLanguageSaves && !isSupportedLanguage(desired.languageId)) {
        outDetail = "Unsupported user_language value; allowed: English, German, French, Spanish, Italian";
        return SettingsError::IncompatibleCombination;
    }
    outDetail.clear();
    return SettingsError::Ok;
}

bool SettingsManager::hasVerifiedBackup(std::string& outSha256) const {
    outSha256.clear();
    if (!pathsSafe()) return false;
    std::string metaText;
    if (fs_.readAll(backupMetaPath(), metaText) != install::FsError::Ok) return false;
    auto kv = parseKeyValueLines(metaText);
    auto it = kv.find("sha256");
    if (it == kv.end() || it->second.size() != 64) return false;
    std::string bakData;
    if (fs_.readAll(backupFilePath(), bakData) != install::FsError::Ok) return false;
    std::string actual = sha256String(bakData);
    if (actual != it->second) return false;
    auto parsed = parseToml(bakData);
    if (!parsed.valid) return false;
    outSha256 = actual;
    return true;
}

RecoveryOutcome SettingsManager::recoverIfNeeded() const {
    RecoveryOutcome out;
    if (!pathsSafe()) {
        out.error = SettingsError::InvalidPath;
        out.detail = "Unsafe settings or backup paths";
        return out;
    }
    std::string journalText;
    if (fs_.readAll(journalPath(), journalText) != install::FsError::Ok) {
        return out; // No journal present -> nothing to recover
    }
    auto kv = parseKeyValueLines(journalText);
    if (kv["state"] != "COMMITTING") {
        // Clean up any leftover temp file if already committed/rolled back
        if (fs_.exists(tempPath())) fs_.removeFile(tempPath());
        return out;
    }

    out.hadPendingJournal = true;
    const std::string oldSha = kv["old_sha256"];
    const std::string newSha = kv["new_sha256"];
    std::string currentData;
    bool targetExists = (fs_.readAll(config_.configPath, currentData) == install::FsError::Ok);
    std::string currentSha = targetExists ? sha256String(currentData) : "";

    if (targetExists && !newSha.empty() && currentSha == newSha) {
        // Replacement succeeded before journal finalize.
        if (fs_.exists(tempPath())) fs_.removeFile(tempPath());
        fs_.writeAllAndSync(journalPath(),
                            buildJournalText("COMMITTED", oldSha, newSha, config_.configPath,
                                             backupFilePath()));
        out.recovered = true;
        out.detail = "Finalized previously committed settings transaction";
        return out;
    }

    if (targetExists && !oldSha.empty() && currentSha == oldSha) {
        // Interrupted before replacement touched gh3.toml.
        if (fs_.exists(tempPath())) fs_.removeFile(tempPath());
        fs_.writeAllAndSync(journalPath(),
                            buildJournalText("ROLLED_BACK", oldSha, newSha, config_.configPath,
                                             backupFilePath()));
        out.recovered = true;
        out.detail = "Cleaned interrupted transaction; original gh3.toml intact";
        return out;
    }

    if (targetExists && currentSha != oldSha && currentSha != newSha) {
        // Ambiguous third state: do NOT overwrite automatically.
        out.error = SettingsError::AmbiguousRecovery;
        out.detail = "Ambiguous gh3.toml after interrupted write; refusing automatic overwrite";
        return out;
    }

    // Target missing or unreadable (e.g., power loss between remove and rename):
    // Restore from verified backup without deleting the backup.
    std::string bakData;
    if (fs_.readAll(backupFilePath(), bakData) != install::FsError::Ok ||
        sha256String(bakData) != oldSha) {
        out.error = SettingsError::CorruptedBackup;
        out.detail = "Backup missing or corrupted during transaction recovery";
        return out;
    }
    if (fs_.writeAllAndSync(tempPath(), bakData) != install::FsError::Ok) {
        out.error = SettingsError::WriteFailed;
        out.detail = "Failed staging backup during recovery";
        return out;
    }
    std::string stagedCheck;
    if (fs_.readAll(tempPath(), stagedCheck) != install::FsError::Ok ||
        sha256String(stagedCheck) != oldSha) {
        out.error = SettingsError::VerificationFailed;
        out.detail = "Staged recovery verification failed";
        return out;
    }
    if (fs_.renameFile(tempPath(), config_.configPath) != install::FsError::Ok) {
        out.error = SettingsError::ReplaceFailedCritical;
        out.detail = "Failed restoring gh3.toml from verified backup";
        return out;
    }
    std::string finalCheck;
    if (fs_.readAll(config_.configPath, finalCheck) != install::FsError::Ok ||
        sha256String(finalCheck) != oldSha) {
        out.error = SettingsError::VerificationFailed;
        out.detail = "Post-recovery SHA-256 verification failed";
        return out;
    }
    fs_.writeAllAndSync(journalPath(),
                        buildJournalText("RECOVERED", oldSha, oldSha, config_.configPath,
                                         backupFilePath()));
    out.recovered = true;
    out.detail = "Recovered gh3.toml from verified backup after interrupted transaction";
    return out;
}

LoadOutcome SettingsManager::load() const {
    LoadOutcome out;
    if (!pathsSafe()) {
        out.error = SettingsError::InvalidPath;
        out.detail = "Invalid or unsafe settings path";
        return out;
    }

    out.recovery = recoverIfNeeded();
    if (out.recovery.error != SettingsError::Ok) {
        out.error = out.recovery.error;
        out.detail = out.recovery.detail;
        return out;
    }

    out.hasValidBackup = hasVerifiedBackup(out.backupSha256);

    std::string text;
    auto err = fs_.readAll(config_.configPath, text);
    if (err == install::FsError::NotFound) {
        out.error = SettingsError::NotFound;
        out.detail = "gh3.toml not found";
        return out;
    }
    if (err != install::FsError::Ok) {
        out.error = SettingsError::InvalidToml;
        out.detail = "Unable to read gh3.toml";
        return out;
    }

    auto doc = parseToml(text);
    if (!doc.valid) {
        out.error = SettingsError::InvalidToml;
        out.detail = doc.error;
        return out;
    }

    bool typesOk = true;
    bool guitarAlt = readRootBool(doc, "input_guitar_alt", false, typesOk);
    bool physical = readRootBool(doc, "input_guitar_motion_physical", false, typesOk);
    bool synth = readRootBool(doc, "input_guitar_motion_synthetic", false, typesOk);
    bool dualSynth = readRootBool(doc, "input_guitar_motion_dual_synthetic", false, typesOk);
    if (!typesOk) {
        out.error = SettingsError::InvalidToml;
        out.detail = "Expected boolean value for motion setting in gh3.toml";
        return out;
    }
    bool modeTypeOk = true;
    std::string modeStr = readRootString(doc, "input_control_mode", modeTypeOk);
    if (!modeTypeOk) {
        out.error = SettingsError::InvalidToml;
        out.detail = "Expected string value for input_control_mode in gh3.toml";
        return out;
    }
    if (modeStr == "controller") {
        out.current.controlMode = ControlMode::Controller;
    } else if (modeStr == "guitar_strumming") {
        out.current.controlMode = ControlMode::GuitarStrumming;
    } else if (modeStr == "guitar_tap") {
        out.current.controlMode = ControlMode::GuitarTap;
    } else if (modeStr.empty()) {
        out.current.controlMode =
            guitarAlt ? ControlMode::GuitarStrumming : ControlMode::Controller;
    } else {
        out.error = SettingsError::InvalidToml;
        out.detail = "Unsupported input_control_mode value in gh3.toml";
        return out;
    }

    int providerCount = int(physical) + int(synth) + int(dualSynth);
    out.hadConflictingProviders = (providerCount > 1);

    // Read-only user_language parsing
    if (!readLanguage(doc, out.current.languageId, out.current.languageExplicit)) {
        out.error = SettingsError::InvalidToml;
        out.detail = "Invalid user_language value in gh3.toml";
        return out;
    }

    bool motionActive =
        controlModeSupportsMotion(out.current.controlMode) && physical && !synth && !dualSynth;
    if (config_.capabilities.independentMotion) {
        bool whammyEnabled = readRootBool(doc, "input_guitar_motion_physical_whammy", true, typesOk);
        bool starPowerEnabled =
            readRootBool(doc, "input_guitar_motion_physical_star_power", true, typesOk);
        if (!typesOk) {
            out.error = SettingsError::InvalidToml;
            out.detail = "Expected boolean value for independent motion channel flag in gh3.toml";
            return out;
        }
        out.current.motionWhammy = motionActive && whammyEnabled;
        out.current.motionStarPower = motionActive && starPowerEnabled;
    } else {
        out.current.motionWhammy = motionActive;
        out.current.motionStarPower = motionActive;
    }
    bool sensTypesOk = true;
    bool clamped = false;
    out.current.whammySensitivityPct =
        readRootSensitivityPct(doc, "input_guitar_motion_whammy_sensitivity",
                               out.current.whammySensitivityExplicit, clamped, sensTypesOk);
    out.current.starPowerSensitivityPct =
        readRootSensitivityPct(doc, "input_guitar_motion_star_power_sensitivity",
                               out.current.starPowerSensitivityExplicit, clamped, sensTypesOk);
    if (!sensTypesOk) {
        out.error = SettingsError::InvalidToml;
        out.detail = "Expected numeric value for motion sensitivity in gh3.toml";
        return out;
    }
    out.hadClampedSensitivity = clamped;
    out.current.strumming = StrummingMode::Controller;
    out.baselineSha256 = sha256String(text);
    out.error = SettingsError::Ok;
    return out;
}

SettingsError SettingsManager::replaceTargetFromStaged(const std::string& stagedPath,
                                                       const std::string& expectedNewSha,
                                                       const std::string& backupPath,
                                                       const std::string& expectedOldSha,
                                                       bool& rolledBackOut,
                                                       std::string& detailOut) const {
    rolledBackOut = false;
    // Try direct atomic rename first (works on POSIX host).
    auto rn = fs_.renameFile(stagedPath, config_.configPath);
    if (rn != install::FsError::Ok) {
        // Switch FAT32/exFAT returns EEXIST when destination exists: remove destination
        // ONLY now (after backup + journal + staged file are all synced & SHA-256 verified).
        auto rm = fs_.removeFile(config_.configPath);
        if (rm != install::FsError::Ok && rm != install::FsError::NotFound) {
            fs_.removeFile(stagedPath);
            detailOut = "Unable to replace existing gh3.toml; original preserved";
            return SettingsError::ReplaceFailedRolledBack;
        }
        rn = fs_.renameFile(stagedPath, config_.configPath);
        if (rn != install::FsError::Ok) {
            // Immediate rollback from verified backup!
            std::string bakData;
            if (fs_.readAll(backupPath, bakData) == install::FsError::Ok &&
                sha256String(bakData) == expectedOldSha &&
                fs_.writeAllAndSync(config_.configPath, bakData) == install::FsError::Ok) {
                std::string checkBack;
                if (fs_.readAll(config_.configPath, checkBack) == install::FsError::Ok &&
                    sha256String(checkBack) == expectedOldSha) {
                    rolledBackOut = true;
                    fs_.removeFile(stagedPath);
                    detailOut = "Replacement failed; rolled back to exact original gh3.toml";
                    return SettingsError::ReplaceFailedRolledBack;
                }
            }
            detailOut = "Replacement and immediate rollback failed; recovery backup retained";
            return SettingsError::ReplaceFailedCritical;
        }
    }

    // Post-write SHA-256 verification
    std::string written;
    if (fs_.readAll(config_.configPath, written) != install::FsError::Ok ||
        sha256String(written) != expectedNewSha) {
        // Rollback from verified backup!
        std::string bakData;
        if (fs_.readAll(backupPath, bakData) == install::FsError::Ok &&
            sha256String(bakData) == expectedOldSha &&
            fs_.writeAllAndSync(config_.configPath, bakData) == install::FsError::Ok) {
            rolledBackOut = true;
        }
        detailOut = "Post-write SHA-256 verification mismatch; rolled back";
        return SettingsError::VerificationFailed;
    }
    return SettingsError::Ok;
}

ApplyOutcome SettingsManager::apply(const ControlSettings& desired,
                                    const std::string& expectedBaselineSha256) const {
    ApplyOutcome out;
    if (!pathsSafe()) {
        out.error = SettingsError::InvalidPath;
        out.detail = "Invalid or unsafe settings path";
        return out;
    }

    out.error = validateDesired(desired, out.detail, config_.capabilities);
    if (out.error != SettingsError::Ok) return out;

    // 1. Read current file and detect external modification
    std::string currentText;
    auto readErr = fs_.readAll(config_.configPath, currentText);
    if (readErr == install::FsError::NotFound) {
        out.error = SettingsError::NotFound;
        out.detail = "gh3.toml not found";
        return out;
    }
    if (readErr != install::FsError::Ok) {
        out.error = SettingsError::InvalidToml;
        out.detail = "Unable to read gh3.toml before apply";
        return out;
    }

    out.oldSha256 = sha256String(currentText);
    if (!expectedBaselineSha256.empty() && out.oldSha256 != expectedBaselineSha256) {
        out.error = SettingsError::ExternalModification;
        out.detail = "gh3.toml was modified externally; reload before applying";
        return out;
    }

    auto doc = parseToml(currentText);
    if (!doc.valid) {
        out.error = SettingsError::InvalidToml;
        out.detail = doc.error;
        return out;
    }

    // Reject conflicting synthetic providers if user is enabling physical motion
    bool typesOk = true;
    bool synth = readRootBool(doc, "input_guitar_motion_synthetic", false, typesOk);
    bool dualSynth = readRootBool(doc, "input_guitar_motion_dual_synthetic", false, typesOk);
    if (!typesOk) {
        out.error = SettingsError::InvalidToml;
        out.detail = "Invalid boolean type in motion provider flags";
        return out;
    }
    const bool motionMode = controlModeSupportsMotion(desired.controlMode);
    const bool enableGuitarAlt = (desired.controlMode == ControlMode::GuitarStrumming);
    const bool enableMotion =
        motionMode && (config_.capabilities.independentMotion
                           ? (desired.motionWhammy || desired.motionStarPower)
                           : (desired.motionWhammy && desired.motionStarPower));
    if (enableMotion && (synth || dualSynth)) {
        out.error = SettingsError::ConflictingProviders;
        out.detail = "Synthetic motion provider active in gh3.toml; resolve conflict first";
        return out;
    }

    // Check sensitivity edits against verified build capabilities
    bool sensTypesOk = true;
    bool dummyClamped = false;
    bool currentWhammySensExplicit = false;
    bool currentSpSensExplicit = false;
    int currentWhammySensPct =
        readRootSensitivityPct(doc, "input_guitar_motion_whammy_sensitivity",
                               currentWhammySensExplicit, dummyClamped, sensTypesOk);
    int currentSpSensPct =
        readRootSensitivityPct(doc, "input_guitar_motion_star_power_sensitivity",
                               currentSpSensExplicit, dummyClamped, sensTypesOk);
    if (!sensTypesOk) {
        out.error = SettingsError::InvalidToml;
        out.detail = "Invalid numeric type in motion sensitivity flags";
        return out;
    }
    const bool whammySensChanged = (desired.whammySensitivityPct != currentWhammySensPct);
    const bool spSensChanged = (desired.starPowerSensitivityPct != currentSpSensPct);
    if ((whammySensChanged || spSensChanged) && !config_.capabilities.motionSensitivity) {
        out.error = SettingsError::UnsupportedFeature;
        out.detail = "Motion sensitivity editing requires a verified Phase 8.2+ GH3-NS build";
        return out;
    }

    // Check read-only vs editable user_language policy against verified build capabilities
    uint32_t currentLangId = 1;
    bool currentLangExplicit = false;
    if (!readLanguage(doc, currentLangId, currentLangExplicit)) {
        out.error = SettingsError::InvalidToml;
        out.detail = "Invalid user_language value in gh3.toml";
        return out;
    }
    const bool languageChanged = (desired.languageId != currentLangId);
    if (languageChanged && !config_.capabilities.crossLanguageSaves) {
        out.error = SettingsError::UnsupportedFeature;
        out.detail = "Game Language editing is disabled for builds without verified cross-language save support";
        return out;
    }

    // 2. Patch ONLY authorized parameters (never unrelated keys)
    std::vector<RootPatch> patches;
    if (config_.capabilities.guitarTap || doc.findRoot("input_control_mode") != nullptr) {
        patches.push_back({"input_control_mode", controlModeTomlValue(desired.controlMode)});
    }
    patches.push_back({"input_guitar_alt", enableGuitarAlt ? "true" : "false"});
    patches.push_back({"input_guitar_motion_physical", enableMotion ? "true" : "false"});
    if (config_.capabilities.independentMotion) {
        patches.push_back({"input_guitar_motion_physical_whammy",
                           (motionMode && desired.motionWhammy) ? "true" : "false"});
        patches.push_back({"input_guitar_motion_physical_star_power",
                           (motionMode && desired.motionStarPower) ? "true" : "false"});
    }
    if (config_.capabilities.motionSensitivity) {
        if (whammySensChanged || currentWhammySensExplicit ||
            desired.whammySensitivityPct != kSensitivityDefaultPct) {
            patches.push_back({"input_guitar_motion_whammy_sensitivity",
                               formatSensitivityToml(desired.whammySensitivityPct)});
        }
        if (spSensChanged || currentSpSensExplicit ||
            desired.starPowerSensitivityPct != kSensitivityDefaultPct) {
            patches.push_back({"input_guitar_motion_star_power_sensitivity",
                               formatSensitivityToml(desired.starPowerSensitivityPct)});
        }
    }
    if (languageChanged) {
        patches.push_back({"user_language", std::to_string(desired.languageId)});
    }
    std::string newText;
    std::string patchErr;
    if (!patchRootToml(currentText, patches, newText, patchErr)) {
        out.error = SettingsError::InvalidToml;
        out.detail = patchErr;
        return out;
    }
    out.newSha256 = sha256String(newText);

    // 3. Preflight free space check
    uint64_t availBytes = 0;
    const uint64_t requiredBytes = config_.minFreeSpaceBytes + uint64_t(newText.size()) * 4u;
    if (fs_.freeSpace(config_.installRoot, availBytes) == install::FsError::Ok &&
        availBytes < requiredBytes) {
        out.error = SettingsError::InsufficientSpace;
        out.detail = "Insufficient SD card space for safe backup and write";
        return out;
    }

    // 4. Create backup directory & write verified backup WITHOUT deleting previous backup until new verifies
    if (fs_.ensureDirs(config_.backupDir) != install::FsError::Ok) {
        out.error = SettingsError::BackupFailed;
        out.detail = "Unable to create launcher backup directory";
        return out;
    }
    if (fs_.writeAllAndSync(backupTempPath(), currentText) != install::FsError::Ok) {
        out.error = SettingsError::BackupFailed;
        out.detail = "Failed writing backup staging file";
        return out;
    }
    std::string bakVerify;
    if (fs_.readAll(backupTempPath(), bakVerify) != install::FsError::Ok ||
        sha256String(bakVerify) != out.oldSha256) {
        fs_.removeFile(backupTempPath());
        out.error = SettingsError::BackupFailed;
        out.detail = "Backup staging SHA-256 verification failed";
        return out;
    }
    // Promote staged backup to backupFilePath (remove old only after staged backup verified!)
    if (fs_.renameFile(backupTempPath(), backupFilePath()) != install::FsError::Ok) {
        fs_.removeFile(backupFilePath());
        if (fs_.renameFile(backupTempPath(), backupFilePath()) != install::FsError::Ok) {
            out.error = SettingsError::BackupFailed;
            out.detail = "Failed promoting verified backup file";
            return out;
        }
    }
    // Re-read promoted backup and write metadata
    bakVerify.clear();
    if (fs_.readAll(backupFilePath(), bakVerify) != install::FsError::Ok ||
        sha256String(bakVerify) != out.oldSha256 ||
        fs_.writeAllAndSync(backupMetaPath(), buildBackupMeta(out.oldSha256, currentText.size())) !=
            install::FsError::Ok) {
        out.error = SettingsError::BackupFailed;
        out.detail = "Failed finalizing backup metadata";
        return out;
    }
    out.backupSha256 = out.oldSha256;

    // 5. Write & verify staged temp file
    if (fs_.writeAllAndSync(tempPath(), newText) != install::FsError::Ok) {
        fs_.removeFile(tempPath());
        out.error = SettingsError::WriteFailed;
        out.detail = "Failed writing temporary gh3.toml";
        return out;
    }
    std::string stagedVerify;
    if (fs_.readAll(tempPath(), stagedVerify) != install::FsError::Ok ||
        sha256String(stagedVerify) != out.newSha256) {
        fs_.removeFile(tempPath());
        out.error = SettingsError::WriteFailed;
        out.detail = "Temporary gh3.toml SHA-256 verification failed";
        return out;
    }

    // 6. Write COMMITTING journal BEFORE mutating target
    if (fs_.writeAllAndSync(journalPath(),
                            buildJournalText("COMMITTING", out.oldSha256, out.newSha256,
                                             config_.configPath, backupFilePath())) !=
        install::FsError::Ok) {
        fs_.removeFile(tempPath());
        out.error = SettingsError::WriteFailed;
        out.detail = "Failed writing transaction journal";
        return out;
    }

    // 7. Safe replacement with automatic rollback on fault
    out.error = replaceTargetFromStaged(tempPath(), out.newSha256, backupFilePath(), out.oldSha256,
                                        out.rolledBack, out.detail);
    if (out.error != SettingsError::Ok) {
        if (out.rolledBack) {
            fs_.writeAllAndSync(journalPath(),
                                buildJournalText("ROLLED_BACK", out.oldSha256, out.newSha256,
                                                 config_.configPath, backupFilePath()));
        }
        return out;
    }

    // 8. Mark journal committed (never delete the verified backup!)
    fs_.writeAllAndSync(journalPath(),
                        buildJournalText("COMMITTED", out.oldSha256, out.newSha256,
                                         config_.configPath, backupFilePath()));
    out.detail = "Settings saved and verified (SHA-256)";
    return out;
}

ApplyOutcome SettingsManager::restorePrevious(bool preserveLanguage) const {
    ApplyOutcome out;
    if (!pathsSafe()) {
        out.error = SettingsError::InvalidPath;
        out.detail = "Invalid or unsafe settings path";
        return out;
    }

    std::string bakSha;
    if (!hasVerifiedBackup(bakSha)) {
        out.error = fs_.exists(backupFilePath()) ? SettingsError::CorruptedBackup
                                                 : SettingsError::NoValidBackup;
        out.detail = out.error == SettingsError::CorruptedBackup
                         ? "Backup failed SHA-256 or TOML validation"
                         : "No verified backup available";
        return out;
    }

    std::string bakData;
    if (fs_.readAll(backupFilePath(), bakData) != install::FsError::Ok ||
        sha256String(bakData) != bakSha) {
        out.error = SettingsError::CorruptedBackup;
        out.detail = "Unable to read verified backup";
        return out;
    }

    std::string curData;
    const auto readErr = fs_.readAll(config_.configPath, curData);
    if (readErr == install::FsError::Ok) {
        out.oldSha256 = sha256String(curData);
    }
    if (preserveLanguage && readErr != install::FsError::NotFound) {
        const auto current = parseToml(curData);
        const auto backup = parseToml(bakData);
        const auto* currentLanguage = current.findRoot("user_language");
        const auto* backupLanguage = backup.findRoot("user_language");
        if (readErr != install::FsError::Ok || !current.valid) {
            out.error = SettingsError::InvalidToml;
            out.detail = "Unable to verify the current language before restoring settings";
            return out;
        }
        if ((currentLanguage == nullptr) != (backupLanguage == nullptr) ||
            (currentLanguage && currentLanguage->value != backupLanguage->value)) {
            out.error = SettingsError::ProtectedSetting;
            out.detail = "Previous configuration would change user_language";
            return out;
        }
    }
    out.newSha256 = bakSha;
    out.backupSha256 = bakSha;

    uint64_t availBytes = 0;
    const uint64_t requiredBytes = config_.minFreeSpaceBytes + uint64_t(bakData.size()) * 2u;
    if (fs_.freeSpace(config_.installRoot, availBytes) == install::FsError::Ok &&
        availBytes < requiredBytes) {
        out.error = SettingsError::InsufficientSpace;
        out.detail = "Insufficient SD card space to restore backup";
        return out;
    }

    if (fs_.writeAllAndSync(tempPath(), bakData) != install::FsError::Ok) {
        fs_.removeFile(tempPath());
        out.error = SettingsError::WriteFailed;
        out.detail = "Failed staging backup restore";
        return out;
    }
    std::string stagedCheck;
    if (fs_.readAll(tempPath(), stagedCheck) != install::FsError::Ok ||
        sha256String(stagedCheck) != bakSha) {
        fs_.removeFile(tempPath());
        out.error = SettingsError::WriteFailed;
        out.detail = "Staged restore verification failed";
        return out;
    }

    if (fs_.writeAllAndSync(journalPath(),
                            buildJournalText("COMMITTING", bakSha, bakSha, config_.configPath,
                                             backupFilePath())) != install::FsError::Ok) {
        fs_.removeFile(tempPath());
        out.error = SettingsError::WriteFailed;
        out.detail = "Failed writing restore journal";
        return out;
    }

    out.error = replaceTargetFromStaged(tempPath(), bakSha, backupFilePath(), bakSha,
                                        out.rolledBack, out.detail);
    if (out.error != SettingsError::Ok) return out;

    fs_.writeAllAndSync(journalPath(),
                        buildJournalText("RESTORED", out.oldSha256, bakSha, config_.configPath,
                                         backupFilePath()));
    out.detail = "Previous configuration restored (SHA-256 verified)";
    return out;
}

} // namespace settings
