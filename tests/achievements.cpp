#include "achievements/manager.hpp"
#include "install/filesystem.hpp"
#include "install/sha256.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {

void check(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        std::abort();
    }
}

void writeText(const std::string& path, const std::string& text) {
    int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    check(fd >= 0, "open writeText");
    if (!text.empty()) {
        ssize_t n = ::write(fd, text.data(), text.size());
        check(n == static_cast<ssize_t>(text.size()), "write writeText");
    }
    ::close(fd);
}

std::string sha256File(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    check(f != nullptr, "open sha256File");
    install::Sha256 sha;
    uint8_t buf[4096];
    for (;;) {
        size_t n = std::fread(buf, 1, sizeof buf, f);
        if (n > 0) sha.update(buf, n);
        if (n < sizeof buf) break;
    }
    std::fclose(f);
    return install::Sha256::toHex(sha.finish());
}

void rmFileIfExists(const std::string& p) { ::unlink(p.c_str()); }

const char* kSampleNames = R"TOML(
title_id = "415607F7"

[[achievements]]
id = 35
gamerscore = 5
flags = 9
label_english = "Bronze Streaker"
description_english = "Earn a 100 note Streak in Career or Quick Play"
locked_english = "Earn a 100 note Streak in Career or Quick Play"
label_spanish = "Quematrastes de bronce"

[[achievements]]
id = 46
gamerscore = 10
flags = 9
label_english = "Perfectionist"
description_english = "100% a song"
locked_english = "100% a song"

[[achievements]]
id = 53
gamerscore = 5
flags = 1
label_english = "Blowin' It"
description_english = "Fail any song 10 times"
locked_english = ""

[[achievements]]
id = 60
gamerscore = 15
flags = 9
label_english = "Incomplete Entry"
)TOML";

} // namespace

int main() {
    char tmpl[] = "/tmp/gh3ns_p7_ach_XXXXXX";
    char* dirC = ::mkdtemp(tmpl);
    check(dirC != nullptr, "mkdtemp");
    const std::string root(dirC);
    const std::string achDir = root + "/achievements";
    check(::mkdir(achDir.c_str(), 0755) == 0, "mkdir achievements");

    const std::string namesPath = achDir + "/names.toml";
    const std::string progPath = achDir + "/415607F7.toml";

    install::PosixReadOnlyFs fs;
    achievements::AchievementsManager mgr(fs, root);

    // 1. Missing installation
    {
        achievements::AchievementsManager badMgr(fs, root + "/does_not_exist");
        auto r = badMgr.load();
        check(r.state == achievements::AchievementsState::InstallNotFound && r.progressUnknown,
              "missing install");
    }

    // 2. Older installation without names.toml (with existing rexglue TOML) -> MetadataMissing (NOT corrupt!)
    {
        const std::string prog =
            "[unlocked.46]\nfiletime = 134412352047196438\n\n[unlocked.35]\nfiletime = 134120549381336476\n";
        writeText(progPath, prog);
        const std::string beforeHash = sha256File(progPath);
        auto r = mgr.load();
        check(r.state == achievements::AchievementsState::MetadataMissing, "metadata missing state");
        check(!r.metadataPresent && r.progressFilePresent && r.progressValid, "progress still valid");
        check(r.unlockedCount == 2 && r.items.size() == 2 && r.items[0].id == 46 && r.items[1].id == 35,
              "unlocked IDs sorted newest first");
        check(r.items[0].unlockedDate == "2026-12-08", "FILETIME date parsed");
        check(sha256File(progPath) == beforeHash, "read-only preservation (no metadata)");
    }

    // 3. Zero achievements unlocked (names.toml present, 415607F7.toml absent)
    {
        rmFileIfExists(progPath);
        writeText(namesPath, kSampleNames);
        auto r = mgr.load();
        check(r.state == achievements::AchievementsState::Ready, "zero unlocked ready");
        check(!r.progressUnknown && r.unlockedCount == 0 && r.totalCount == 4 && r.lockedCount == 4,
              "zero unlocked counts");
        check(r.progressPercent == 0 && r.earnedGamerscore == 0 && r.totalGamerscore == 35,
              "zero unlocked gamerscore");
        check(r.hadIncompleteMetadata, "detected incomplete metadata entry");
        // Verify Secret Achievement (ID 53, flags=1) is hidden while locked!
        bool sawSecret = false;
        for (const auto& a : r.items) {
            if (a.id == 53) {
                sawSecret = true;
                check(a.isSecret && !a.unlocked, "secret locked");
                check(a.displayLabel() == "Secret Achievement", "secret title hidden");
                check(a.displayDescription().find("Fail any song") == std::string::npos,
                      "secret description hidden");
            }
        }
        check(sawSecret, "found secret entry");
    }

    // 4. Partial unlock (modern [unlocked.<id>] format) + secret unlocked + filters + byte-for-byte read-only
    {
        const std::string prog =
            "# Achievement unlock state\n"
            "[unlocked.46]\nfiletime = 134412352047196438\n\n"
            "[unlocked.53]\nfiletime = 134411647258147042\n";
        writeText(progPath, prog);
        const std::string hNames = sha256File(namesPath);
        const std::string hProg = sha256File(progPath);

        auto r = mgr.load();
        check(r.state == achievements::AchievementsState::Ready, "partial ready");
        check(r.unlockedCount == 2 && r.lockedCount == 2 && r.totalCount == 4, "partial counts");
        check(r.progressPercent == 50 && r.earnedGamerscore == 15 && r.totalGamerscore == 35,
              "partial percent & gamerscore");
        // Unlocked first (46 newest, then 53), then locked (35, 60)
        check(r.items[0].id == 46 && r.items[1].id == 53 && r.items[2].id == 35 && r.items[3].id == 60,
              "sort order");
        // Secret ID 53 is now unlocked -> real name & description revealed!
        check(r.items[1].isSecret && r.items[1].unlocked, "secret unlocked");
        check(r.items[1].displayLabel() == "Blowin' It", "secret label revealed");
        check(r.items[1].displayDescription() == "Fail any song 10 times", "secret desc revealed");

        // Filters
        check(achievements::AchievementsManager::filterIndices(r, achievements::FilterMode::All).size() == 4,
              "filter All");
        check(achievements::AchievementsManager::filterIndices(r, achievements::FilterMode::Unlocked).size() == 2,
              "filter Unlocked");
        check(achievements::AchievementsManager::filterIndices(r, achievements::FilterMode::Locked).size() == 2,
              "filter Locked");

        // Strictly read-only: zero byte changes
        check(sha256File(namesPath) == hNames && sha256File(progPath) == hProg,
              "strict read-only byte preservation");
    }

    // 5. Legacy array format (unlocked = [35, 46, 53, 60]) -> All unlocked!
    {
        writeText(progPath, "unlocked = [35, 46, 53, 60]\n");
        const std::string hProg = sha256File(progPath);
        auto r = mgr.load();
        check(r.state == achievements::AchievementsState::Ready && r.legacyProgressFormat, "legacy format");
        check(r.unlockedCount == 4 && r.lockedCount == 0 && r.progressPercent == 100 &&
                  r.earnedGamerscore == 35,
              "all unlocked");
        check(sha256File(progPath) == hProg, "legacy file NOT migrated or rewritten");
    }

    // 6. Unknown unlocked ID + duplicate IDs in names.toml
    {
        std::string dupNames = std::string(kSampleNames) +
                               "\n[[achievements]]\nid = 35\ngamerscore = 999\nlabel_english = \"Dup\"\n";
        writeText(namesPath, dupNames);
        writeText(progPath, "[unlocked.999]\nfiletime = 134412352047196438\n");
        auto r = mgr.load();
        check(r.state == achievements::AchievementsState::Ready, "dup+unknown ready");
        check(r.hadDuplicateIds && r.hadUnknownUnlockIds, "flagged dup & unknown");
        check(r.totalGamerscore == 35, "duplicate ignored in totalGamerscore");
        check(r.unlockedCount == 1 && r.items[0].id == 999 && r.items[0].unknownMetadata &&
                  r.items[0].displayLabel() == "Achievement #999",
              "unknown unlock preserved");
    }

    // 7. Invalid / corrupt progress TOML -> ProgressInvalid & progressUnknown=true (NEVER 0 unlocked!)
    {
        writeText(namesPath, kSampleNames);
        writeText(progPath, "[unlocked.badid]\nfiletime = nope\n");
        auto r = mgr.load();
        check(r.state == achievements::AchievementsState::ProgressInvalid && r.progressUnknown,
              "invalid progress marked unknown");
    }

    // 8. Truncated / corrupt names.toml -> MetadataInvalid
    {
        writeText(namesPath, "title_id = \"415607F7\"\n[[achievements\n");
        writeText(progPath, "unlocked = []\n");
        auto r = mgr.load();
        check(r.state == achievements::AchievementsState::MetadataInvalid, "truncated names invalid");
    }

    rmFileIfExists(namesPath);
    rmFileIfExists(progPath);
    ::rmdir(achDir.c_str());
    ::rmdir(root.c_str());

    std::printf("achievements_viewer tests passed\n");
    return 0;
}
