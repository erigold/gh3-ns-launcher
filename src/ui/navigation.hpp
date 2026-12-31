#pragma once
#include <cstdint>

namespace ui {
struct Input {
    bool connected = true, up = false, down = false, left = false, right = false,
         accept = false, back = false, quit = false, refresh = false, stats = false;
    int stick = 0;
    int stickX = 0;
};
enum class Intent {
    none,
    refresh,
    launch,
    exit,
    stats,
    verify,
    cancel,
    openSettings,
    settingsToggle,
    settingsApply,
    settingsResetSensitivity,
    settingsDiscard,
    settingsRestore,
    openSongs,
    songsRefresh,
    songsStartTransfer,
    songsStopTransfer,
    songsDeleteConfirm,
    openUpdates,
    updatesCheck,
    updatesInstall,
    updatesRestart,
    updatesCancel,
    backupInspect,
    backupCreate,
    backupRestore,
    backupCancel,
    openAchievements,
    achievementsRefresh,
    achievementsFilter,
};
enum class SongsSubmode {
    library = 0,
    deleteConfirm = 1,
    transfer = 2,
};
enum SettingsRow {
    controlModeRow, whammyRow, whammySensitivityRow, starPowerRow, starPowerSensitivityRow,
    settingsActionsRow
};
struct Navigation {
    int selected = 0;
    int statusAction = 0;   // Installation Status: 0 = Verify/Cancel, 1 = Refresh, 2 = Back
    int settingsRow = controlModeRow;
    int settingsAction = 0; // Settings Actions: 0=Apply, 1=ResetSens, 2=Discard, 3=Restore, 4=Back
    bool settingsChecking = false, settingsSensitivity = false;
    int lastToggleDir = 1;  // -1 when toggled Left, +1 when toggled Right or A
    SongsSubmode songsMode = SongsSubmode::library;
    int songIndex = 0;       // Selected song index in library
    int songsAction = 0;     // 0=Transfer, 1=Delete, 2=Refresh, 3=Back
    int deleteConfirmBtn = 0; // 0=Cancel (safe default), 1=Confirm Delete
    int updatesAction = 0;   // Updates: 0=Check/Cancel, 1=Download&Install/Restart, 2=Back
    int achFilter = 0;       // Achievements: 0=All, 1=Unlocked, 2=Locked
    int backupAction = 0;
    bool backupConfirm = false, backupBusy = false;
    int achIndex = 0;        // Selected achievement index in filtered view
    bool detail = false, connected = false;

    bool settingsRowVisible(int row) const {
        return settingsSensitivity || (row != whammySensitivityRow && row != starPowerSensitivityRow);
    }
    bool settingsActionVisible(int action) const { return settingsSensitivity || action != 1; }
    void setSettingsSensitivity(bool supported) {
        settingsSensitivity = supported;
        if (!settingsRowVisible(settingsRow)) settingsRow = controlModeRow;
        if (!settingsActionVisible(settingsAction)) settingsAction = 0;
    }

    Intent step(Input in, uint64_t ms, bool verifying = false, int songCount = 0,
                bool updating = false, bool restartReady = false, int achCount = 0) {
        if (backupBusy) {
            bool cancel = in.connected && in.back && !previous.back;
            previous = in;
            return cancel ? Intent::backupCancel : Intent::none;
        }
        if (!in.connected) {
            connected = false;
            detail = false;
            songsMode = SongsSubmode::library;
            direction = 0;
            hDirection = 0;
            return Intent::none;
        }
        int threshold = direction ? 9500 : 16500;
        int dir = int(in.down || in.stick < -threshold) - int(in.up || in.stick > threshold);
        int hThreshold = hDirection ? 9500 : 16500;
        int hdir = int(in.right || in.stickX > hThreshold) - int(in.left || in.stickX < -hThreshold);
        bool neutral = !dir && !hdir && !in.up && !in.down && !in.left && !in.right &&
                       !in.accept && !in.quit && !in.back && !in.refresh && !in.stats;
        if (!connected) {
            connected = neutral;
            previous = {};
            return Intent::none;
        }
        auto prev = previous;
        previous = in;
        if (detail && selected == 6) {
            if (in.back && !prev.back) {
                if (!backupConfirm) detail = false;
                backupConfirm = false;
            } else if (!backupConfirm && hdir && !hDirection) {
                backupAction = (backupAction + hdir + 3) % 3;
            } else if (in.refresh && !prev.refresh && !backupConfirm) {
                return Intent::backupInspect;
            } else if (in.accept && !prev.accept && !hdir && !dir) {
                if (backupAction == 2)
                    detail = false;
                else if (!backupConfirm)
                    backupConfirm = true;
                else {
                    backupConfirm = false;
                    return backupAction ? Intent::backupRestore : Intent::backupCreate;
                }
            }
            hDirection = hdir;
            return in.quit && !prev.quit ? Intent::exit : Intent::none;
        }
        if (in.quit && !prev.quit)
            return Intent::exit;
        if (in.back && !prev.back) {
            if (detail && selected == 4 && updating) {
                return Intent::updatesCancel;
            }
            if (detail && selected == 3) {
                if (songsMode == SongsSubmode::deleteConfirm) {
                    songsMode = SongsSubmode::library;
                    deleteConfirmBtn = 0;
                    return Intent::none;
                }
                if (songsMode == SongsSubmode::transfer) {
                    songsMode = SongsSubmode::library;
                    return Intent::songsStopTransfer;
                }
            }
            detail = false;
            return Intent::none;
        }
        if (in.stats && !prev.stats)
            return Intent::stats;
        if (in.refresh && !prev.refresh) {
            if (detail && selected == 3 && songsMode == SongsSubmode::library) {
                return Intent::songsRefresh;
            }
            if (detail && selected == 4) {
                return updating ? Intent::none : Intent::updatesCheck;
            }
            if (detail && selected == 5) {
                return Intent::achievementsRefresh;
            }
            return Intent::refresh;
        }
        if (!detail && dir && (direction != dir || ms >= repeat)) {
            selected = (selected + dir + 8) % 8;
            repeat = ms + (direction == dir ? 130 : 370);
        }
        if (detail && selected == 1 && hdir && (hDirection != hdir || ms >= hRepeat)) {
            statusAction = (statusAction + hdir + 3) % 3;
            hRepeat = ms + (hDirection == hdir ? 130 : 370);
        }
        if (detail && selected == 2) {
            if (settingsChecking) return Intent::none;
            if (dir && (direction != dir || ms >= repeat)) {
                constexpr int count = settingsActionsRow + 1;
                do {
                    settingsRow = (settingsRow + dir + count) % count;
                } while (!settingsRowVisible(settingsRow));
                repeat = ms + (direction == dir ? 130 : 370);
            }
            if (hdir && (hDirection != hdir || ms >= hRepeat)) {
                hRepeat = ms + (hDirection == hdir ? 130 : 370);
                if (settingsRow == settingsActionsRow) {
                    do {
                        settingsAction = (settingsAction + hdir + 5) % 5;
                    } while (!settingsActionVisible(settingsAction));
                } else {
                    direction = dir;
                    hDirection = hdir;
                    lastToggleDir = hdir;
                    return Intent::settingsToggle;
                }
            }
        }
        if (detail && selected == 3) {
            if (songsMode == SongsSubmode::library) {
                if (songCount > 0 && dir && (direction != dir || ms >= repeat)) {
                    songIndex = (songIndex + dir + songCount) % songCount;
                    repeat = ms + (direction == dir ? 130 : 370);
                } else if (songCount <= 0) {
                    songIndex = 0;
                }
                if (hdir && (hDirection != hdir || ms >= hRepeat)) {
                    songsAction = (songsAction + hdir + 4) % 4;
                    hRepeat = ms + (hDirection == hdir ? 130 : 370);
                }
            } else if (songsMode == SongsSubmode::deleteConfirm) {
                if (hdir && (hDirection != hdir || ms >= hRepeat)) {
                    deleteConfirmBtn = (deleteConfirmBtn + hdir + 2) % 2;
                    hRepeat = ms + (hDirection == hdir ? 130 : 370);
                }
            }
        }
        if (detail && selected == 4 && hdir && (hDirection != hdir || ms >= hRepeat)) {
            updatesAction = (updatesAction + hdir + 3) % 3;
            hRepeat = ms + (hDirection == hdir ? 130 : 370);
        }
        if (detail && selected == 5) {
            if (achCount > 0 && dir && (direction != dir || ms >= repeat)) {
                achIndex = (achIndex + dir + achCount) % achCount;
                repeat = ms + (direction == dir ? 130 : 370);
            } else if (achCount <= 0) {
                achIndex = 0;
            }
            if (hdir && (hDirection != hdir || ms >= hRepeat)) {
                achFilter = (achFilter + hdir + 3) % 3;
                achIndex = 0;
                hRepeat = ms + (hDirection == hdir ? 130 : 370);
                direction = dir;
                hDirection = hdir;
                return Intent::achievementsFilter;
            }
        }
        direction = dir;
        hDirection = hdir;
        if (!dir && !hdir && !in.up && !in.down && !in.left && !in.right &&
            in.accept && !prev.accept && !in.back) {
            if (!detail) {
                detail = true;
                if (selected == 6) {
                    backupConfirm = false;
                    backupAction = 0;
                    return Intent::backupInspect;
                }
                if (selected == 1) statusAction = 0;
                if (selected == 2) {
                    settingsRow = controlModeRow;
                    settingsAction = 0;
                    return Intent::openSettings;
                }
                if (selected == 3) {
                    songsMode = SongsSubmode::library;
                    songIndex = 0;
                    songsAction = 0;
                    deleteConfirmBtn = 0;
                    return Intent::openSongs;
                }
                if (selected == 4) {
                    updatesAction = 0;
                    return Intent::openUpdates;
                }
                if (selected == 5) {
                    achFilter = 0;
                    achIndex = 0;
                    return Intent::openAchievements;
                }
            } else if (selected == 0) {
                return Intent::launch;
            } else if (selected == 1) {
                if (statusAction == 0)
                    return verifying ? Intent::cancel : Intent::verify;
                if (statusAction == 1)
                    return Intent::refresh;
                detail = false;
            } else if (selected == 2) {
                if (settingsRow != settingsActionsRow) {
                    lastToggleDir = 1;
                    return Intent::settingsToggle;
                }
                if (settingsAction == 0) return Intent::settingsApply;
                if (settingsAction == 1) return Intent::settingsResetSensitivity;
                if (settingsAction == 2) return Intent::settingsDiscard;
                if (settingsAction == 3) return Intent::settingsRestore;
                detail = false;
            } else if (selected == 3) {
                if (songsMode == SongsSubmode::library) {
                    if (songsAction == 0) {
                        songsMode = SongsSubmode::transfer;
                        return Intent::songsStartTransfer;
                    }
                    if (songsAction == 1) {
                        if (songCount > 0) {
                            songsMode = SongsSubmode::deleteConfirm;
                            deleteConfirmBtn = 0; // Cancel selected by default
                        }
                        return Intent::none;
                    }
                    if (songsAction == 2) return Intent::songsRefresh;
                    detail = false;
                } else if (songsMode == SongsSubmode::deleteConfirm) {
                    if (deleteConfirmBtn == 1) {
                        songsMode = SongsSubmode::library;
                        deleteConfirmBtn = 0;
                        return Intent::songsDeleteConfirm;
                    }
                    songsMode = SongsSubmode::library;
                    deleteConfirmBtn = 0;
                    return Intent::none;
                } else if (songsMode == SongsSubmode::transfer) {
                    songsMode = SongsSubmode::library;
                    return Intent::songsStopTransfer;
                }
            } else if (selected == 4) {
                if (updatesAction == 0) {
                    return updating ? Intent::updatesCancel : Intent::updatesCheck;
                }
                if (updatesAction == 1) {
                    if (updating) return Intent::none;
                    return restartReady ? Intent::updatesRestart : Intent::updatesInstall;
                }
                if (updating) return Intent::updatesCancel;
                detail = false;
            }
        }
        return Intent::none;
    }

  private:
    Input previous{};
    uint64_t repeat = 0;
    uint64_t hRepeat = 0;
    int direction = 0;
    int hDirection = 0;
};
} // namespace ui
