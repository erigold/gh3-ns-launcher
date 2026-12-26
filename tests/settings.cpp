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

        // Enable both motion controls
        ControlSettings desired = loaded.current;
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
        split1.motionWhammy = true;
        split1.motionStarPower = false;
        check(mgr.apply(split1, loaded.baselineSha256).error ==
                  SettingsError::IncompatibleCombination,
              "whammy-only rejected");

        ControlSettings split2 = loaded.current;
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
        both.motionWhammy = both.motionStarPower = true;
        auto okSwitch = mgr.apply(both, loaded.baselineSha256);
        check(okSwitch.error == SettingsError::Ok, "Switch EEXIST replace succeeds");

        // 9b. Simulate rename failure AFTER remove -> automatic rollback to exact pre-apply state!
        auto loaded2 = mgr.load();
        std::string preFailText;
        ffs.readAll(cfg.configPath, preFailText);
        ffs.failAllRenamesToTarget = true;
        ControlSettings off = loaded2.current;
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

        // All 4 combinations must apply cleanly and preserve user_language untouched.
        struct Combo {
            bool wh;
            bool sp;
            bool expectMaster;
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
            d.motionWhammy = c.wh;
            d.motionStarPower = c.sp;
            auto ap = mgr.apply(d, baseline);
            check(ap.error == SettingsError::Ok, "independent combo apply succeeded");
            baseline = ap.newSha256;
            auto rd = mgr.load();
            check(rd.error == SettingsError::Ok && rd.current.motionWhammy == c.wh &&
                      rd.current.motionStarPower == c.sp && rd.current.languageId == 5,
                  "independent combo round-trip preserved exact flags and user_language");
            std::string raw;
            pfs.readAll(cfg.configPath, raw);
            auto doc = parseToml(raw);
            check(doc.valid && doc.findRoot("input_guitar_alt")->value.boolVal == c.expectMaster &&
                      doc.findRoot("input_guitar_motion_physical")->value.boolVal ==
                          c.expectMaster &&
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
                want.motionWhammy = (langId == 5 || langId == 6);
                want.motionStarPower = (langId == 3 || langId == 5);
                want.languageId = langId;
                auto ap = mgr.apply(want, base);
                check(ap.error == SettingsError::Ok, "cand language+motion apply ok");
                base = ap.newSha256;
                auto rd = mgr.load();
                check(rd.error == SettingsError::Ok && rd.current.languageId == langId &&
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

    std::puts("settings_tests: ALL PASS");
    return 0;
}
