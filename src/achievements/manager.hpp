#pragma once
#include "install/filesystem.hpp"
#include "install/paths.hpp"
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace achievements {

inline constexpr const char* kDefaultTitleId = "415607F7";
inline constexpr uint32_t kFlagShowUnachieved = 0x08u;

enum class AchievementsState {
    InstallNotFound,
    Ready,
    MetadataMissing,
    MetadataInvalid,
    ProgressInvalid,
};

enum class FilterMode {
    All = 0,
    Unlocked = 1,
    Locked = 2,
};

struct AchievementItem {
    uint32_t id = 0;
    uint32_t gamerscore = 0;
    uint32_t flags = kFlagShowUnachieved;
    bool hasFlags = false;
    bool isSecret = false;
    bool unlocked = false;
    bool unknownMetadata = false;
    bool incompleteMetadata = false;
    int64_t unlockedUnix = -1; // -1 = locked, 0 = unlocked (unknown date), >0 = UTC unix sec
    std::string unlockedDate;  // "YYYY-MM-DD" or ""

    // Raw localized strings from names.toml
    std::string label;
    std::string description;
    std::string lockedDescription;

    // Safe display strings (respect secret achievement hiding while locked!)
    std::string displayLabel() const;
    std::string displayDescription() const;
};

struct AchievementsReport {
    AchievementsState state = AchievementsState::InstallNotFound;
    std::string achievementsDir;
    std::string namesPath;
    std::string progressPath;
    std::string titleId = kDefaultTitleId;

    bool metadataPresent = false;
    bool metadataValid = false;
    bool progressFilePresent = false;
    bool progressValid = false;
    bool progressUnknown = false;
    bool legacyProgressFormat = false;
    bool hadDuplicateIds = false;
    bool hadUnknownUnlockIds = false;
    bool hadIncompleteMetadata = false;

    unsigned totalCount = 0;
    unsigned unlockedCount = 0;
    unsigned lockedCount = 0;
    unsigned progressPercent = 0; // 0..100
    uint32_t earnedGamerscore = 0;
    uint32_t totalGamerscore = 0;

    std::string detail;
    std::vector<AchievementItem> items;
};

// Strictly read-only Achievements Viewer backend.
// Consumes GH3-NS / PortZone names.toml + rexglue <TitleID>.toml without ever writing,
// migrating, or repairing progress files.
class AchievementsManager {
public:
    explicit AchievementsManager(const install::ReadOnlyFs& fs,
                                 std::string userRoot = "sdmc:/switch/gh3-nx/gh3");

    void setUserRoot(std::string userRoot);
    const std::string& userRoot() const { return userRoot_; }

    AchievementsReport load() const;

    static std::vector<size_t> filterIndices(const AchievementsReport& report, FilterMode mode);
    static std::string formatUtcDate(int64_t unixSec);
    static int64_t filetimeToUnix(int64_t filetime);
    static const char* stateLabel(AchievementsState st);

private:
    const install::ReadOnlyFs& fs_;
    std::string userRoot_;
};

} // namespace achievements
