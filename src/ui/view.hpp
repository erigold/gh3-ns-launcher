#pragma once
#include "backup/manager.hpp"
#include "achievements/manager.hpp"
#include "app/core.hpp"
#include "art.hpp"
#include "install/manager.hpp"
#include "navigation.hpp"
#include "settings/manager.hpp"
#include "songs/manager.hpp"
#include "songs/transfer_server.hpp"
#include "update/manager.hpp"
#include <SDL.h>
#include <string>
#include <string_view>

namespace ui {
struct Sprite {
    SDL_Texture *image = nullptr;
    int w = 0, h = 0;
};

struct StatusViewData {
    install::InstallationReport report;
    install::VerificationProgress progress;
    bool verifying = false;
    bool preLaunchVerifying = false;
    bool hasReport = false;
};

struct SettingsViewData {
    bool loaded = false;
    bool loadFailed = false;
    bool hasBackup = false;
    bool independentMotion = false;
    bool crossLanguageSaves = false;
    bool motionSensitivity = false;
    bool guitarTap = false;
    bool messageIsError = false;
    bool messageIsOk = false;
    settings::ControlSettings saved{};
    settings::ControlSettings draft{};
    app::Key messageKey = app::Key::unchanged;
    bool hasMessage = false;

    bool hasPending() const { return loaded && !loadFailed && (draft != saved); }
};

struct SongsViewData {
    bool loaded = false;
    songs::LibraryResult library{};
    songs::TransferStatus transfer{};
    bool hasMessage = false;
    bool messageIsError = false;
    bool messageIsOk = false;
    std::string messageText;
};

struct UpdatesViewData {
    bool busy = false;
    bool checking = false;
    bool installing = false;
    bool restartReady = false;
    bool hasCheck = false;
    update::CheckReport report{};
    update::ProgressInfo progress{};
    update::InstallResult lastInstall{};
    bool hasMessage = false;
    bool messageIsError = false;
    bool messageIsOk = false;
    std::string messageText;
    std::string installedLauncherVersion = update::kLauncherVersion;
};

struct AchievementsViewData {
    bool loaded = false;
    achievements::AchievementsReport report{};
    std::vector<size_t> filteredIndices;
};

struct View {
    backup::Report backupData;
    uint64_t backupKiB = 0;
    bool backupCommit = false;
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    std::array<Sprite, static_cast<unsigned>(Art::count)> sprites{};
    bool open();
    bool load(const unsigned char *data, size_t length);
    void draw(const Navigation &nav, app::Key status, bool checking = false,
              const StatusViewData *statusData = nullptr,
              const SettingsViewData *settingsData = nullptr,
              const SongsViewData *songsData = nullptr,
              const UpdatesViewData *updatesData = nullptr,
              const AchievementsViewData *achData = nullptr);
    void close();
    ~View() { close(); }
    View() = default;
    View(const View &) = delete;
    View &operator=(const View &) = delete;

  private:
    void put(Art, int x, int y, int w = 0, int h = 0, double angle = 0, int color = 0xffffff);
    void label(app::Key, int x, int y, int maxWidth, int color, int height = 0);
    int measureText(std::string_view text, float scale = 1.0f) const;
    void drawText(std::string_view text, int x, int y, int maxWidth, int color, float scale = 1.0f);
    void drawInstallStatusModal(const Navigation &nav, app::Key status,
                                const StatusViewData &data);
    void drawSettingsModal(const Navigation &nav, const SettingsViewData &data);
    void drawCustomSongsModal(const Navigation &nav, const SongsViewData &data);
    void drawUpdatesModal(const Navigation &nav, const UpdatesViewData &data);
    void drawAchievementsModal(const Navigation &nav, const AchievementsViewData &data);
};
} // namespace ui
