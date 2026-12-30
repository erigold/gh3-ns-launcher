#include "install/sha256.hpp"
#include "settings/manager.hpp"
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

using namespace settings;
namespace fs = std::filesystem;

static void check(bool ok, const char* msg) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        std::abort();
    }
}

static std::string shaOf(const std::string& s) {
    install::Sha256 h;
    h.update(reinterpret_cast<const uint8_t*>(s.data()), s.size());
    return install::Sha256::toHex(h.finish());
}

struct TempDir {
    fs::path root;
    TempDir() {
        root = fs::temp_directory_path() /
               ("gh3_settings_test_" + std::to_string(getpid()) + "_" + std::to_string(rand()));
        fs::create_directories(root);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};

struct FaultSettingsFs final : SettingsFs {
    PosixSettingsFs base;
    uint64_t fakeFreeBytes = UINT64_MAX;
    std::string failWriteSubstr;
    std::string corruptWriteSubstr;
    bool failRenameWhenDstExists = false; // simulates Switch FAT32 EEXIST behavior
    bool failAllRenamesToTarget = false;
    std::string targetPath;

    install::FsError readAll(const std::string& path, std::string& out) const override {
        return base.readAll(path, out);
    }
    install::FsError writeAllAndSync(const std::string& path,
                                     const std::string& data) const override {
        if (!failWriteSubstr.empty() && path.find(failWriteSubstr) != std::string::npos) {
            return install::FsError::IoError;
        }
        if (!corruptWriteSubstr.empty() && path.find(corruptWriteSubstr) != std::string::npos) {
            std::string partial = data.size() > 10 ? data.substr(0, data.size() / 2) : "x";
            return base.writeAllAndSync(path, partial);
        }
        return base.writeAllAndSync(path, data);
    }
    install::FsError renameFile(const std::string& from, const std::string& to) const override {
        if (failAllRenamesToTarget && to == targetPath) {
            return install::FsError::IoError;
        }
        if (failRenameWhenDstExists && base.exists(to)) {
            return install::FsError::IoError;
        }
        return base.renameFile(from, to);
    }
    install::FsError removeFile(const std::string& path) const override {
        return base.removeFile(path);
    }
    install::FsError ensureDirs(const std::string& dirPath) const override {
        return base.ensureDirs(dirPath);
    }
    bool exists(const std::string& path) const override { return base.exists(path); }
    install::FsError freeSpace(const std::string& path, uint64_t& outBytes) const override {
        if (fakeFreeBytes != UINT64_MAX) {
            outBytes = fakeFreeBytes;
            return install::FsError::Ok;
        }
        return base.freeSpace(path, outBytes);
    }
};

static SettingsConfig makeCfg(const fs::path& root) {
    SettingsConfig cfg;
    cfg.installRoot = (root / "switch/gh3-nx").string();
    cfg.configPath = (root / "switch/gh3-nx/gh3.toml").string();
    cfg.backupDir = (root / "switch/gh3-ns-launcher/backups").string();
    fs::create_directories(cfg.installRoot);
    return cfg;
}

int main() {
    // 1. TOML parser validation & invalid syntax rejection
    {
        check(!parseToml("broken line without equals\n").valid, "missing = rejected");
        check(!parseToml("key = \"unclosed\n").valid, "unclosed string rejected");
        check(!parseToml("a = true\na = false\n").valid, "duplicate key rejected");
        check(!parseToml("[unclosed\na = 1\n").valid, "unclosed table rejected");
        check(!parseToml("a = invalid_ident\n").valid, "bare invalid val rejected");
        check(parseToml("# comment\ngh3_renderer = \"native\"\nuser_language = 5\n").valid,
              "valid TOML accepted");
    }

    // 2. Legacy TOML without motion keys + comments + unknown keys + tables + CRLF + read-only language
    {
        TempDir td;
        auto cfg = makeCfg(td.root);
        PosixSettingsFs pfs;
        const std::string original =
            "# Header comment\r\n"
            "gh3_renderer = \"native\" # inline\r\n"
            "custom_unknown_param = \"preserve_me\"\r\n"
            "user_language = 5\r\n"
            "\r\n"
            "[custom_section]\r\n"
            "nested_flag = true\r\n";
        check(pfs.writeAllAndSync(cfg.configPath, original) == install::FsError::Ok, "write orig");
        std::string origSha = shaOf(original);

        SettingsManager mgr(pfs, cfg);
        auto loaded = mgr.load();
        check(loaded.error == SettingsError::Ok, "load legacy TOML");
        check(!loaded.current.motionWhammy && !loaded.current.motionStarPower, "defaults false");
        check(loaded.current.languageExplicit && loaded.current.languageId == 5,
              "read-only Spanish language detected");
        check(loaded.baselineSha256 == origSha, "baseline sha matches");

        // Enable Guitar Strumming + both motion controls
        ControlSettings desired = loaded.current;
        desired.controlMode = ControlMode::GuitarStrumming;
        desired.motionWhammy = true;
        desired.motionStarPower = true;
        auto applied = mgr.apply(desired, loaded.baselineSha256);
        check(applied.error == SettingsError::Ok, "apply motion ON");
        check(applied.oldSha256 == origSha && applied.newSha256 != origSha, "sha updated");

        std::string afterText;
        check(pfs.readAll(cfg.configPath, afterText) == install::FsError::Ok, "read applied");
        check(afterText.find("# Header comment\r\n") != std::string::npos, "comment preserved");
        check(afterText.find("custom_unknown_param = \"preserve_me\"") != std::string::npos,
              "unknown key preserved");
        check(afterText.find("user_language = 5") != std::string::npos, "language untouched");
        check(afterText.find("[custom_section]\r\nnested_flag = true") != std::string::npos,
              "table preserved");
        auto reloaded = mgr.load();
        check(reloaded.error == SettingsError::Ok && reloaded.current.motionWhammy &&
                  reloaded.current.motionStarPower && reloaded.current.languageId == 5,
              "reloaded motion ON and language intact");
        check(reloaded.hasValidBackup && reloaded.backupSha256 == origSha, "verified backup ready");

        // Restore previous configuration -> EXACT byte-for-byte original SHA-256!
        auto restored = mgr.restorePrevious();
        check(restored.error == SettingsError::Ok, "restore previous ok");
        std::string restoredText;
        check(pfs.readAll(cfg.configPath, restoredText) == install::FsError::Ok, "read restored");
        check(restoredText == original && shaOf(restoredText) == origSha,
              "exact byte-for-byte restore");
        // Verify backup was NOT deleted
        std::string bakSha;
        check(mgr.hasVerifiedBackup(bakSha) && bakSha == origSha, "backup retained after restore");
    }

    // 3. Commented-out template keys uncommented cleanly in place
    {
        TempDir td;
        auto cfg = makeCfg(td.root);
        PosixSettingsFs pfs;
        const std::string tmpl =
            "# Detached Joy-Con motion is opt-in.\n"
            "# input_guitar_alt = true\n"
            "# input_guitar_motion_physical = true\n"
            "input_guitar_motion_physical_star_power_deg = 25.0\n"
            "input_guitar_motion_physical_whammy_full_deg = 30.0\n";
        check(pfs.writeAllAndSync(cfg.configPath, tmpl) == install::FsError::Ok, "write tmpl");
        SettingsManager mgr(pfs, cfg);
        auto loaded = mgr.load();
        check(loaded.error == SettingsError::Ok && !loaded.current.motionWhammy, "template off");
        ControlSettings on = loaded.current;
        on.controlMode = ControlMode::GuitarStrumming;
        on.motionWhammy = true;
        on.motionStarPower = true;
        auto ap = mgr.apply(on, loaded.baselineSha256);
        check(ap.error == SettingsError::Ok, "apply on template");
        std::string text;
        check(pfs.readAll(cfg.configPath, text) == install::FsError::Ok, "read tmpl after");
        check(text.find("\ninput_guitar_alt = true\n") != std::string::npos, "uncommented alt");
        check(text.find("\ninput_guitar_motion_physical = true\n") != std::string::npos,
              "uncommented physical");
        check(text.find("input_guitar_motion_physical_star_power_deg = 25.0") != std::string::npos,
              "thresholds preserved");
    }

    // 4. Incompatible combinations & conflicting providers
    {
        TempDir td;
        auto cfg = makeCfg(td.root);
        PosixSettingsFs pfs;
        pfs.writeAllAndSync(cfg.configPath, "input_guitar_motion_synthetic = true\n");
        SettingsManager mgr(pfs, cfg);
        auto loaded = mgr.load();
        check(loaded.error == SettingsError::Ok, "load synth config");

        ControlSettings split1 = loaded.current;
        split1.controlMode = ControlMode::GuitarStrumming;
        split1.motionWhammy = true;
        split1.motionStarPower = false;
        check(mgr.apply(split1, loaded.baselineSha256).error ==
                  SettingsError::IncompatibleCombination,
              "whammy-only rejected");

        ControlSettings split2 = loaded.current;
        split2.controlMode = ControlMode::GuitarStrumming;
        split2.motionWhammy = false;
        split2.motionStarPower = true;
        check(mgr.apply(split2, loaded.baselineSha256).error ==
                  SettingsError::IncompatibleCombination,
              "star-power-only rejected");

        ControlSettings strum = loaded.current;
        strum.strumming = StrummingMode::JoyConMotion;
        check(mgr.apply(strum, loaded.baselineSha256).error == SettingsError::UnsupportedFeature,
              "motion strumming rejected");

        ControlSettings both = loaded.current;
        both.controlMode = ControlMode::GuitarStrumming;
        both.motionWhammy = true;
        both.motionStarPower = true;
        check(mgr.apply(both, loaded.baselineSha256).error == SettingsError::ConflictingProviders,
              "conflicting synthetic provider rejected");
    }

    // 5. External modification detection
    {
        TempDir td;
        auto cfg = makeCfg(td.root);
        PosixSettingsFs pfs;
        pfs.writeAllAndSync(cfg.configPath, "gh3_renderer = \"native\"\n");
        SettingsManager mgr(pfs, cfg);
        auto loaded = mgr.load();
        // External edit happens before user applies
        const std::string extText = "gh3_renderer = \"native\"\nlog_level = \"debug\"\n";
        pfs.writeAllAndSync(cfg.configPath, extText);
        ControlSettings both = loaded.current;
        both.controlMode = ControlMode::GuitarStrumming;
        both.motionWhammy = both.motionStarPower = true;
        auto ap = mgr.apply(both, loaded.baselineSha256);
        check(ap.error == SettingsError::ExternalModification, "external mod detected");
        std::string stillExt;
        pfs.readAll(cfg.configPath, stillExt);
        check(stillExt == extText, "external modification not overwritten");
    }

    // 6. Insufficient free space
    {
        TempDir td;
        auto cfg = makeCfg(td.root);
        FaultSettingsFs ffs;
        ffs.base.writeAllAndSync(cfg.configPath, "gh3_renderer = \"native\"\n");
        ffs.fakeFreeBytes = 1024;
        SettingsManager mgr(ffs, cfg);
        auto loaded = mgr.load();
        ControlSettings both = loaded.current;
        both.controlMode = ControlMode::GuitarStrumming;
        both.motionWhammy = both.motionStarPower = true;
        check(mgr.apply(both, loaded.baselineSha256).error == SettingsError::InsufficientSpace,
              "low space rejected");
    }

    // 7. Backup write failure -> original preserved
    {
        TempDir td;
        auto cfg = makeCfg(td.root);
        FaultSettingsFs ffs;
        const std::string orig = "gh3_renderer = \"native\"\n";
        ffs.base.writeAllAndSync(cfg.configPath, orig);
        ffs.failWriteSubstr = ".bak.tmp";
        SettingsManager mgr(ffs, cfg);
        auto loaded = mgr.load();
        ControlSettings both = loaded.current;
        both.controlMode = ControlMode::GuitarStrumming;
        both.motionWhammy = both.motionStarPower = true;
        check(mgr.apply(both, loaded.baselineSha256).error == SettingsError::BackupFailed,
              "backup failure caught");
        std::string after;
        ffs.readAll(cfg.configPath, after);
        check(after == orig, "target untouched on backup failure");
    }

    // 8. Incomplete/corrupted temp write -> original preserved
    {
        TempDir td;
        auto cfg = makeCfg(td.root);
        FaultSettingsFs ffs;
        const std::string orig = "gh3_renderer = \"native\"\n";
        ffs.base.writeAllAndSync(cfg.configPath, orig);
        ffs.corruptWriteSubstr = ".launcher.tmp";
        SettingsManager mgr(ffs, cfg);
        auto loaded = mgr.load();
        ControlSettings both = loaded.current;
        both.controlMode = ControlMode::GuitarStrumming;
        both.motionWhammy = both.motionStarPower = true;
        check(mgr.apply(both, loaded.baselineSha256).error == SettingsError::WriteFailed,
              "incomplete temp write rejected");
        std::string after;
        ffs.readAll(cfg.configPath, after);
        check(after == orig, "target untouched on incomplete write");
    }

    // 9. Switch FAT32 EEXIST replacement path + replacement failure with automatic rollback
    {
        TempDir td;
        auto cfg = makeCfg(td.root);
        FaultSettingsFs ffs;
        ffs.targetPath = cfg.configPath;
        const std::string orig = "gh3_renderer = \"native\"\n";
        ffs.base.writeAllAndSync(cfg.configPath, orig);
        SettingsManager mgr(ffs, cfg);
        auto loaded = mgr.load();

        // 9a. Simulate Switch FAT32 EEXIST when destination exists (must succeed via remove+rename)
        ffs.failRenameWhenDstExists = true;
        ControlSettings both = loaded.current;
        both.controlMode = ControlMode::GuitarStrumming;
        both.motionWhammy = both.motionStarPower = true;
        auto okSwitch = mgr.apply(both, loaded.baselineSha256);
        check(okSwitch.error == SettingsError::Ok, "Switch EEXIST replace succeeds");

        // 9b. Simulate rename failure AFTER remove -> automatic rollback to exact pre-apply state!
        auto loaded2 = mgr.load();
        std::string preFailText;
        ffs.readAll(cfg.configPath, preFailText);
        ffs.failAllRenamesToTarget = true;
        ControlSettings off = loaded2.current;
        off.controlMode = ControlMode::Controller;
        off.motionWhammy = off.motionStarPower = false;
        auto failRes = mgr.apply(off, loaded2.baselineSha256);
        check(failRes.error == SettingsError::ReplaceFailedRolledBack && failRes.rolledBack,
              "replace failure triggers automatic rollback");
        std::string afterRollback;
        ffs.readAll(cfg.configPath, afterRollback);
        check(afterRollback == preFailText, "rollback restored exact pre-failure bytes");
    }

    // 10. Interrupted transaction recovery (crash right after remove before rename!)
    {
        TempDir td;
        auto cfg = makeCfg(td.root);
        PosixSettingsFs pfs;
        const std::string orig = "gh3_renderer = \"native\"\nlog_level = \"info\"\n";
        std::string origSha = shaOf(orig);
        pfs.ensureDirs(cfg.backupDir);
        pfs.writeAllAndSync(cfg.backupDir + "/gh3.toml.bak", orig);
        pfs.writeAllAndSync(cfg.backupDir + "/gh3.toml.bak.meta",
                            "version=1\nsha256=" + origSha + "\nbytes=" + std::to_string(orig.size()) + "\n");
        pfs.writeAllAndSync(cfg.backupDir + "/journal.txt",
                            "version=1\nstate=COMMITTING\nold_sha256=" + origSha +
                                "\nnew_sha256=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n"
                                "target=" + cfg.configPath + "\nbackup=" + cfg.backupDir + "/gh3.toml.bak\n");
        // Notice: gh3.toml does NOT exist (simulating power loss mid-replace!)
        SettingsManager mgr(pfs, cfg);
        auto loaded = mgr.load();
        check(loaded.error == SettingsError::Ok && loaded.recovery.hadPendingJournal &&
                  loaded.recovery.recovered,
              "interrupted transaction recovered automatically");
        std::string recovered;
        pfs.readAll(cfg.configPath, recovered);
        check(recovered == orig && shaOf(recovered) == origSha,
              "recovered gh3.toml matches original byte-for-byte");
        std::string bakSha;
        check(mgr.hasVerifiedBackup(bakSha) && bakSha == origSha,
              "verified backup preserved after recovery");
    }

    // 11. Invalid TOML file refused on load
    {
        TempDir td;
        auto cfg = makeCfg(td.root);
        PosixSettingsFs pfs;
        pfs.writeAllAndSync(cfg.configPath, "input_guitar_alt = \"not_a_bool\"\n");
        SettingsManager mgr(pfs, cfg);
        check(mgr.load().error == SettingsError::InvalidToml, "wrong type rejected on load");
    }

    // 12. Phase 4.1 capability detection: 0.5.0-69d4437 vs independent-motion build vs unknown
    {
        auto stableCaps = install::capabilitiesForVerifiedSha256(
            install::kDefaultManifest,
            "cdc70107d79b70643365ddf0d8527a2b7cbca4c5e99371ada88fcbad76d976d7");
        check(!stableCaps.independentMotion && !stableCaps.motionStrumming &&
                  !stableCaps.crossLanguageSaves,
              "0.5.0-69d4437 reports conservative coupled capabilities");

        auto indepCaps = install::capabilitiesForVerifiedSha256(
            install::kDefaultManifest,
            "52f419aac46810df64950f66952ffee953f11e7b594bc6244684b753d3a177ed");
        check(indepCaps.independentMotion && !indepCaps.motionStrumming &&
                  !indepCaps.crossLanguageSaves,
              "p41-indep-motion reports independentMotion=true only");

        auto saveCaps = install::capabilitiesForVerifiedSha256(
            install::kDefaultManifest,
            "82dd79d9a5acacbbda58b0eb4f51739082bab6303eb37d45ec267836979754f1");
        check(!saveCaps.independentMotion && !saveCaps.motionStrumming &&
                  saveCaps.crossLanguageSaves,
              "p41-save-compat reports crossLanguageSaves=true only");

        auto unknownCaps = install::capabilitiesForVerifiedSha256(
            install::kDefaultManifest,
            "0000000000000000000000000000000000000000000000000000000000000000");
        check(!unknownCaps.independentMotion && !unknownCaps.motionStrumming &&
                  !unknownCaps.crossLanguageSaves,
              "unknown SHA-256 falls back to conservative capabilities");

        TempDir td;
        auto cfg = makeCfg(td.root);
        cfg.capabilities = indepCaps;
        PosixSettingsFs pfs;
        // Legacy gh3.toml with physical motion on and NO independent flags -> loads as both true.
        pfs.writeAllAndSync(cfg.configPath,
                            "gh3_renderer = \"native\"\n"
                            "input_guitar_alt = true\n"
                            "input_guitar_motion_physical = true\n"
                            "user_language = 5\n");
        SettingsManager mgr(pfs, cfg);
        auto leg = mgr.load();
        check(leg.error == SettingsError::Ok && leg.current.motionWhammy &&
                  leg.current.motionStarPower && leg.current.languageId == 5,
              "legacy gh3.toml loads as (true, true) on independent-motion build");

        // All 4 combinations under Guitar Strumming mode must apply cleanly and preserve user_language untouched.
        struct Combo {
            bool wh;
            bool sp;
            bool expectPhysical;
        };
        const Combo combos[] = {
            {true, false, true},
            {false, true, true},
            {false, false, false},
            {true, true, true},
        };
        std::string baseline = leg.baselineSha256;
        for (const auto& c : combos) {
            ControlSettings d = leg.current;
            d.controlMode = ControlMode::GuitarStrumming;
            d.motionWhammy = c.wh;
            d.motionStarPower = c.sp;
            auto ap = mgr.apply(d, baseline);
            check(ap.error == SettingsError::Ok, "independent combo apply succeeded");
            baseline = ap.newSha256;
            auto rd = mgr.load();
            check(rd.error == SettingsError::Ok &&
                      rd.current.controlMode == ControlMode::GuitarStrumming &&
                      rd.current.motionWhammy == c.wh &&
                      rd.current.motionStarPower == c.sp && rd.current.languageId == 5,
                  "independent combo round-trip preserved exact flags and user_language");
            std::string raw;
            pfs.readAll(cfg.configPath, raw);
            auto doc = parseToml(raw);
            check(doc.valid && doc.findRoot("input_guitar_alt")->value.boolVal == true &&
                      doc.findRoot("input_guitar_motion_physical")->value.boolVal ==
                          c.expectPhysical &&
                      doc.findRoot("input_guitar_motion_physical_whammy")->value.boolVal == c.wh &&
                      doc.findRoot("input_guitar_motion_physical_star_power")->value.boolVal ==
                          c.sp &&
                      doc.findRoot("user_language")->value.intVal == 5,
                  "TOML keys match independent motion contract and never alter user_language");
        }

        // StrummingMode::JoyConMotion remains blocked even on independent-motion build.
        ControlSettings badStrum{};
        badStrum.strumming = StrummingMode::JoyConMotion;
        check(mgr.apply(badStrum, baseline).error == SettingsError::UnsupportedFeature,
              "motion strumming remains blocked until physical validation passes");
    }

    // 13. Phase 4.2 Candidate A+B: editable 5-language selector gated strictly by verified SHA-256
    {
        auto candCaps = install::capabilitiesForVerifiedSha256(
            install::kDefaultManifest,
            "dc79da7ac75c077b1660308942058119b90fc546ded86e10cd889f6832ac73fb");
        check(candCaps.independentMotion && !candCaps.motionStrumming &&
                  candCaps.crossLanguageSaves,
              "0.5.0-p42-candidate reports independentMotion=true, motionStrumming=false, crossLanguageSaves=true");

        // Language cycling covers all 5 Multi5 IDs cleanly in both directions.
        check(SettingsManager::nextLanguage(1, 1) == 3 && SettingsManager::nextLanguage(3, 1) == 4 &&
                  SettingsManager::nextLanguage(4, 1) == 5 &&
                  SettingsManager::nextLanguage(5, 1) == 6 &&
                  SettingsManager::nextLanguage(6, 1) == 1 &&
                  SettingsManager::nextLanguage(1, -1) == 6,
              "Multi5 language cycling forward/backward");

        // On 0.5.0-69d4437 (crossLanguageSaves=false), language edits MUST be rejected.
        {
            TempDir td;
            auto cfg = makeCfg(td.root);
            cfg.capabilities = install::capabilitiesForVerifiedSha256(
                install::kDefaultManifest,
                "cdc70107d79b70643365ddf0d8527a2b7cbca4c5e99371ada88fcbad76d976d7");
            PosixSettingsFs pfs;
            const std::string orig = "gh3_renderer = \"native\"\n";
            pfs.writeAllAndSync(cfg.configPath, orig);
            SettingsManager mgr(pfs, cfg);
            auto ld = mgr.load();
            ControlSettings want = ld.current;
            want.languageId = 5;
            auto ap = mgr.apply(want, ld.baselineSha256);
            check(ap.error == SettingsError::UnsupportedFeature,
                  "language edit rejected on 0.5.0-69d4437");
            std::string after;
            pfs.readAll(cfg.configPath, after);
            check(after == orig, "gh3.toml unchanged after rejected language edit");
        }

        // On 0.5.0-p42-candidate, all 5 languages + independent motion apply transactionally & restore cleanly.
        {
            TempDir td;
            auto cfg = makeCfg(td.root);
            cfg.capabilities = candCaps;
            PosixSettingsFs pfs;
            const std::string orig =
                "# keep this comment\ngh3_renderer = \"native\"\ngh3_native_max_anisotropy = 2\n";
            pfs.writeAllAndSync(cfg.configPath, orig);
            const std::string origSha = shaOf(orig);
            SettingsManager mgr(pfs, cfg);
            auto ld = mgr.load();
            check(ld.error == SettingsError::Ok && ld.current.languageId == 1, "cand default EN");

            std::string base = ld.baselineSha256;
            for (uint32_t langId : {3u, 4u, 5u, 6u, 1u}) {
                ControlSettings want{};
                want.controlMode = (langId == 3 || langId == 5 || langId == 6)
                                       ? ControlMode::GuitarStrumming
                                       : ControlMode::Controller;
                want.motionWhammy = (langId == 5 || langId == 6);
                want.motionStarPower = (langId == 3 || langId == 5);
                want.languageId = langId;
                auto ap = mgr.apply(want, base);
                check(ap.error == SettingsError::Ok, "cand language+motion apply ok");
                base = ap.newSha256;
                auto rd = mgr.load();
                check(rd.error == SettingsError::Ok && rd.current.languageId == langId &&
                          rd.current.controlMode == want.controlMode &&
                          rd.current.motionWhammy == want.motionWhammy &&
                          rd.current.motionStarPower == want.motionStarPower,
                      "cand language+motion reload matched");
                std::string raw;
                pfs.readAll(cfg.configPath, raw);
                check(raw.find("# keep this comment") != std::string::npos &&
                          raw.find("gh3_native_max_anisotropy = 2") != std::string::npos,
                      "unrelated comments and TOML keys preserved");
            }

            // Reject invalid language ID
            ControlSettings badLang{};
            badLang.languageId = 99;
            check(mgr.apply(badLang, base).error == SettingsError::IncompatibleCombination,
                  "invalid language ID rejected");

            // Reject motion strumming
            ControlSettings badStrum{};
            badStrum.strumming = StrummingMode::JoyConMotion;
            check(mgr.apply(badStrum, base).error == SettingsError::UnsupportedFeature,
                  "motion strumming still blocked on p42-candidate");

            // Verify restorePrevious works cleanly
            auto rst = mgr.restorePrevious();
            check(rst.error == SettingsError::Ok, "restorePrevious ok after language edits");
            (void)origSha;
        }
    }

    // 14. Phase 8.2: Control Mode (Controller default vs Guitar Strumming) + Motion Sensitivity
    {
        auto p82Caps = install::capabilitiesForVerifiedSha256(
            install::kDefaultManifest,
            "a30e6348bbef9644d0487fad23c78f3e7aa8973412759e718f66bff9e478c5f2");
        check(p82Caps.independentMotion && !p82Caps.motionStrumming &&
                  p82Caps.crossLanguageSaves && p82Caps.motionSensitivity,
              "0.5.0-p82-controls reports motionSensitivity=true and motionStrumming=false");

        auto p81Caps = install::capabilitiesForVerifiedSha256(
            install::kDefaultManifest,
            "15fb8e5b5ee90c3eeeee78761e35dd0e0c6be616f25b7511730a0123eac1b22d");
        check(p81Caps.independentMotion && !p81Caps.motionStrumming &&
                  p81Caps.crossLanguageSaves && !p81Caps.motionSensitivity,
              "0.5.0-p81-cache-prep keeps motionSensitivity=false");

        // Sensitivity helpers & clamping
        check(SettingsManager::stepSensitivity(100, 1) == 110 &&
                  SettingsManager::stepSensitivity(100, -1) == 90 &&
                  SettingsManager::stepSensitivity(50, -1) == 50 &&
                  SettingsManager::stepSensitivity(200, 1) == 200,
              "sensitivity stepping bounded to [50, 200]");
        check(SettingsManager::formatSensitivityToml(50) == "0.50" &&
                  SettingsManager::formatSensitivityToml(100) == "1.00" &&
                  SettingsManager::formatSensitivityToml(150) == "1.50" &&
                  SettingsManager::formatSensitivityToml(200) == "2.00",
              "sensitivity TOML formatting");

        // Capability gating: sensitivity edit rejected on p81 build
        {
            TempDir td;
            auto cfg = makeCfg(td.root);
            cfg.capabilities = p81Caps;
            PosixSettingsFs pfs;
            const std::string orig = "gh3_renderer = \"native\"\n";
            pfs.writeAllAndSync(cfg.configPath, orig);
            SettingsManager mgr(pfs, cfg);
            auto ld = mgr.load();
            check(ld.error == SettingsError::Ok &&
                      ld.current.controlMode == ControlMode::Controller &&
                      ld.current.whammySensitivityPct == 100 &&
                      ld.current.starPowerSensitivityPct == 100,
                  "legacy TOML defaults to Controller + 100% sensitivity");
            ControlSettings want = ld.current;
            want.whammySensitivityPct = 150;
            check(mgr.apply(want, ld.baselineSha256).error == SettingsError::UnsupportedFeature,
                  "sensitivity edit rejected on non-p82 build");
        }

        // Full Phase 8.2 workflow: Guitar Strumming buttons-only, independent motion + sensitivity,
        // Reset Sensitivity, Controller mode + motion rejection, out-of-range clamp & rejection, unknown preservation.
        {
            TempDir td;
            auto cfg = makeCfg(td.root);
            cfg.capabilities = p82Caps;
            PosixSettingsFs pfs;
            const std::string orig =
                "# user header\n"
                "gh3_renderer = \"native\"\n"
                "custom_keep_me = 42\n"
                "input_guitar_motion_whammy_sensitivity = 9.5\n"
                "input_guitar_motion_star_power_sensitivity = 0.1\n";
            pfs.writeAllAndSync(cfg.configPath, orig);
            SettingsManager mgr(pfs, cfg);
            auto ld = mgr.load();
            check(ld.error == SettingsError::Ok && ld.hadClampedSensitivity &&
                      ld.current.whammySensitivityPct == 200 &&
                      ld.current.starPowerSensitivityPct == 50,
                  "out-of-range TOML sensitivities clamped safely on load");

            // Reject Controller mode + motion ON
            ControlSettings badMode = ld.current;
            badMode.controlMode = ControlMode::Controller;
            badMode.motionWhammy = true;
            check(mgr.apply(badMode, ld.baselineSha256).error ==
                      SettingsError::IncompatibleCombination,
                  "Controller mode rejects motion ON");

            // Reject out-of-range sensitivity in apply
            ControlSettings badSens = ld.current;
            badSens.whammySensitivityPct = 250;
            check(mgr.apply(badSens, ld.baselineSha256).error ==
                      SettingsError::IncompatibleCombination,
                  "out-of-range sensitivity rejected on apply");

            // Apply Guitar Strumming (buttons only, motion OFF) + custom sensitivities
            ControlSettings buttonsOnly = ld.current;
            buttonsOnly.controlMode = ControlMode::GuitarStrumming;
            buttonsOnly.motionWhammy = false;
            buttonsOnly.motionStarPower = false;
            buttonsOnly.whammySensitivityPct = 60;
            buttonsOnly.starPowerSensitivityPct = 150;
            auto ap1 = mgr.apply(buttonsOnly, ld.baselineSha256);
            check(ap1.error == SettingsError::Ok, "apply Guitar Strumming buttons-only ok");
            auto rd1 = mgr.load();
            check(rd1.error == SettingsError::Ok && !rd1.hadClampedSensitivity &&
                      rd1.current.controlMode == ControlMode::GuitarStrumming &&
                      !rd1.current.motionWhammy && !rd1.current.motionStarPower &&
                      rd1.current.whammySensitivityPct == 60 &&
                      rd1.current.starPowerSensitivityPct == 150,
                  "reload Guitar Strumming buttons-only + sensitivities");

            // Enable both motion effects + change sensitivities, then Reset Sensitivity to 100%
            ControlSettings motionHigh = rd1.current;
            motionHigh.motionWhammy = true;
            motionHigh.motionStarPower = true;
            motionHigh.whammySensitivityPct = 200;
            motionHigh.starPowerSensitivityPct = 180;
            auto ap2 = mgr.apply(motionHigh, rd1.baselineSha256);
            check(ap2.error == SettingsError::Ok, "apply high sensitivity motion ok");
            auto rd2 = mgr.load();
            check(rd2.error == SettingsError::Ok && rd2.current.motionWhammy &&
                      rd2.current.motionStarPower && rd2.current.whammySensitivityPct == 200 &&
                      rd2.current.starPowerSensitivityPct == 180,
                  "reload high sensitivity motion");

            ControlSettings resetSens = rd2.current;
            resetSens.whammySensitivityPct = kSensitivityDefaultPct;
            resetSens.starPowerSensitivityPct = kSensitivityDefaultPct;
            auto ap3 = mgr.apply(resetSens, rd2.baselineSha256);
            check(ap3.error == SettingsError::Ok, "apply reset sensitivity ok");
            std::string rawAfter;
            pfs.readAll(cfg.configPath, rawAfter);
            auto docAfter = parseToml(rawAfter);
            check(docAfter.valid &&
                      docAfter.findRoot("custom_keep_me")->value.intVal == 42 &&
                      rawAfter.find("# user header") != std::string::npos &&
                      rawAfter.find("input_guitar_motion_whammy_sensitivity = 1.00") != std::string::npos &&
                      rawAfter.find("input_guitar_motion_star_power_sensitivity = 1.00") != std::string::npos,
                  "reset sensitivity writes 1.00 and preserves unknown keys/comments");

            // Switch back to Controller mode default
            ControlSettings backCtrl = resetSens;
            backCtrl.controlMode = ControlMode::Controller;
            backCtrl.motionWhammy = false;
            backCtrl.motionStarPower = false;
            auto ap4 = mgr.apply(backCtrl, ap3.newSha256);
            check(ap4.error == SettingsError::Ok, "switch back to Controller mode ok");
            auto rd4 = mgr.load();
            check(rd4.error == SettingsError::Ok &&
                      rd4.current.controlMode == ControlMode::Controller &&
                      !rd4.current.motionWhammy && !rd4.current.motionStarPower,
                  "reload Controller mode default");
        }

        // Invalid sensitivity type in TOML rejected cleanly
        {
            TempDir td;
            auto cfg = makeCfg(td.root);
            cfg.capabilities = p82Caps;
            PosixSettingsFs pfs;
            pfs.writeAllAndSync(cfg.configPath,
                                "input_guitar_motion_whammy_sensitivity = \"high\"\n");
            SettingsManager mgr(pfs, cfg);
            check(mgr.load().error == SettingsError::InvalidToml,
                  "wrong sensitivity TOML type rejected on load");
        }
    }

    // 15. Phase 8.2.1, Phase 9 (0.6.0) & 0.7.0: Guitar Tap mode, 3-way selector, TOML precedence, capability gating
    {
        auto v070Caps = install::capabilitiesForVerifiedSha256(
            install::kDefaultManifest,
            "27975200e72f7b7598016e0472b4c96ebd21160b034dd1e2cf171ca9a6527358");
        check(v070Caps.independentMotion && !v070Caps.motionStrumming &&
                  v070Caps.crossLanguageSaves && v070Caps.motionSensitivity &&
                  v070Caps.guitarTap,
              "0.7.0 reports full capabilities with motionStrumming=false");

        auto p9Caps = install::capabilitiesForVerifiedSha256(
            install::kDefaultManifest,
            "234146193d5708a07f863a7abaa740578b7a5b598591b9dc0f7540b0fac53598");
        check(p9Caps.independentMotion && !p9Caps.motionStrumming &&
                  p9Caps.crossLanguageSaves && p9Caps.motionSensitivity &&
                  p9Caps.guitarTap,
              "0.6.0 reports full Phase 9 capabilities with motionStrumming=false");

        auto p821Caps = install::capabilitiesForVerifiedSha256(
            install::kDefaultManifest,
            "acfedc28a755876252c47a1e878d123225d88ed4f81171196abf512e93a810e4");
        check(p821Caps.independentMotion && !p821Caps.motionStrumming &&
                  p821Caps.crossLanguageSaves && p821Caps.motionSensitivity &&
                  p821Caps.guitarTap,
              "0.5.0-p821-guitar-tap reports guitarTap=true and motionStrumming=false");

        auto p82Caps = install::capabilitiesForVerifiedSha256(
            install::kDefaultManifest,
            "a30e6348bbef9644d0487fad23c78f3e7aa8973412759e718f66bff9e478c5f2");
        check(!p82Caps.guitarTap, "0.5.0-p82-controls keeps guitarTap=false");

        // 3-way mode cycling (when allowed) and 2-way cycling (when older build)
        check(SettingsManager::nextControlMode(ControlMode::Controller, 1, true) ==
                  ControlMode::GuitarStrumming &&
              SettingsManager::nextControlMode(ControlMode::GuitarStrumming, 1, true) ==
                  ControlMode::GuitarTap &&
              SettingsManager::nextControlMode(ControlMode::GuitarTap, 1, true) ==
                  ControlMode::Controller &&
              SettingsManager::nextControlMode(ControlMode::Controller, -1, true) ==
                  ControlMode::GuitarTap,
              "3-way Control Mode cycling forward/backward");
        check(SettingsManager::nextControlMode(ControlMode::GuitarStrumming, 1, false) ==
                  ControlMode::Controller,
              "2-way Control Mode cycling on older builds");

        // Capability gating: Guitar Tap rejected on Phase 8.2 build
        {
            TempDir td;
            auto cfg = makeCfg(td.root);
            cfg.capabilities = p82Caps;
            PosixSettingsFs pfs;
            pfs.writeAllAndSync(cfg.configPath, "gh3_renderer = \"native\"\n");
            SettingsManager mgr(pfs, cfg);
            auto ld = mgr.load();
            ControlSettings tap = ld.current;
            tap.controlMode = ControlMode::GuitarTap;
            check(mgr.apply(tap, ld.baselineSha256).error == SettingsError::UnsupportedFeature,
                  "Guitar Tap rejected on non-p821 build");
        }

        // TOML precedence: input_control_mode overrides legacy input_guitar_alt;
        // absent/empty input_control_mode preserves legacy input_guitar_alt.
        {
            TempDir td;
            auto cfg = makeCfg(td.root);
            cfg.capabilities = p821Caps;
            PosixSettingsFs pfs;
            pfs.writeAllAndSync(cfg.configPath,
                                "gh3_renderer = \"native\"\n"
                                "input_control_mode = \"guitar_tap\"\n"
                                "input_guitar_alt = true\n"
                                "input_guitar_motion_physical = true\n"
                                "input_guitar_motion_physical_whammy = true\n"
                                "input_guitar_motion_physical_star_power = false\n"
                                "input_guitar_motion_whammy_sensitivity = 1.40\n"
                                "input_guitar_motion_star_power_sensitivity = 1.20\n"
                                "custom_user_key = \"keep\"\n");
            SettingsManager mgr(pfs, cfg);
            auto ld = mgr.load();
            check(ld.error == SettingsError::Ok &&
                      ld.current.controlMode == ControlMode::GuitarTap &&
                      ld.current.motionWhammy && !ld.current.motionStarPower &&
                      ld.current.whammySensitivityPct == 140 &&
                      ld.current.starPowerSensitivityPct == 120,
                  "input_control_mode overrides legacy input_guitar_alt and preserves motion/sens");

            // Apply Guitar Tap with both motion effects ON + sensitivities -> writes input_control_mode="guitar_tap" & input_guitar_alt=false
            ControlSettings want = ld.current;
            want.motionStarPower = true;
            auto ap = mgr.apply(want, ld.baselineSha256);
            check(ap.error == SettingsError::Ok, "apply Guitar Tap with motion ok");
            std::string raw;
            pfs.readAll(cfg.configPath, raw);
            auto doc = parseToml(raw);
            check(doc.valid &&
                      doc.findRoot("input_control_mode")->value.strVal == "guitar_tap" &&
                      doc.findRoot("input_guitar_alt")->value.boolVal == false &&
                      doc.findRoot("input_guitar_motion_physical")->value.boolVal == true &&
                      doc.findRoot("input_guitar_motion_physical_whammy")->value.boolVal == true &&
                      doc.findRoot("input_guitar_motion_physical_star_power")->value.boolVal == true &&
                      doc.findRoot("custom_user_key")->value.strVal == "keep",
                  "Guitar Tap writes exact TOML keys and preserves unknown keys");

            // Empty input_control_mode falls back to legacy input_guitar_alt = true -> GuitarStrumming
            pfs.writeAllAndSync(cfg.configPath,
                                "input_control_mode = \"\"\ninput_guitar_alt = true\n");
            auto leg = mgr.load();
            check(leg.error == SettingsError::Ok &&
                      leg.current.controlMode == ControlMode::GuitarStrumming,
                  "empty input_control_mode preserves legacy input_guitar_alt=true");

            // Invalid input_control_mode rejected cleanly
            pfs.writeAllAndSync(cfg.configPath, "input_control_mode = \"auto_strum\"\n");
            check(mgr.load().error == SettingsError::InvalidToml,
                  "unsupported input_control_mode rejected on load");
            pfs.writeAllAndSync(cfg.configPath, "input_control_mode = 7\n");
            check(mgr.load().error == SettingsError::InvalidToml,
                  "non-string input_control_mode rejected on load");
        }
    }

    std::puts("settings_tests: ALL PASS");
    return 0;
}
