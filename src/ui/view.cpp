#include "view.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <zlib.h>

namespace ui {
using K = app::Key;
using A = Art;
constexpr int paper = 0xf6ecd7, ink = 0x211d19, red = 0x9d201d, green = 0x246b35, amber = 0x9c6211;
constexpr K labels[] = {K::launch,  K::status, K::settings, K::songs,
                        K::updates, K::awards, K::backup,   K::about};
constexpr K hints[] = {K::openGame, K::verify,   K::tune,    K::manage,
                       K::release,  K::progress, K::protect, K::credits};

namespace {

K stateKey(install::InstallState state) {
    using S = install::InstallState;
    switch (state) {
    case S::Ready: return K::stateReady;
    case S::NotFound: return K::stateNotFound;
    case S::Incomplete: return K::stateIncomplete;
    case S::Corrupted: return K::stateCorrupted;
    case S::Unsupported: return K::stateUnsupported;
    case S::UnknownBuild: return K::stateUnknownBuild;
    case S::VerificationError: return K::stateVerifyError;
    case S::Unverified: return K::stateUnverified;
    }
    return K::stateVerifyError;
}

int stateColor(install::InstallState state) {
    using S = install::InstallState;
    switch (state) {
    case S::Ready: return green;
    case S::Unverified:
    case S::UnknownBuild: return amber;
    default: return red;
    }
}

A stateBadge(install::InstallState state) {
    using S = install::InstallState;
    switch (state) {
    case S::Ready: return A::ready_green;
    case S::Unverified:
    case S::UnknownBuild: return A::update_yellow;
    default: return A::error_red;
    }
}

std::string formatVersion(const install::InstallationReport &r) {
    if (r.versionSource == install::VersionSource::ManifestSha256 && !r.verifiedBuildId.empty()) {
        return r.verifiedBuildId + " (" + app::text(K::valManifestOk) + ")";
    }
    if (r.versionSource == install::VersionSource::NacpHintOnly && !r.nroNacpVersion.empty()) {
        return r.nroNacpVersion + " (" + app::text(K::valNacpHint) + ")";
    }
    if (r.state == install::InstallState::UnknownBuild) {
        return app::text(K::stateUnknownBuild);
    }
    return app::text(K::valUnknown);
}

std::string formatPath(const install::InstallationReport &r) {
    if (r.rootPath.empty()) return app::text(K::valUnavailable);
    std::string out = r.rootPath;
    if (!r.alternatives.empty()) {
        char buf[32];
        std::snprintf(buf, sizeof buf, " (+%zu %s)", r.alternatives.size(), app::text(K::valAlt));
        out += buf;
    }
    return out;
}

std::string formatExec(const install::InstallationReport &r) {
    if (r.hadPathError) return app::text(K::valPathError);
    if (r.hadIoError && r.nroError == install::NroError::ReadError) return app::text(K::valReadError);
    if (!r.nroExists) return app::text(K::valMissingNro);
    if (!r.nroStructValid) return app::text(K::valNroCorrupt);
    std::string sizeStr = install::Manager::formatBytes(r.nroSize);
    if (r.nroHashed && r.nroHashKnown && r.nroSizeMatchesManifest) {
        return std::string(app::text(K::valNroVerified)) + " - " + sizeStr;
    }
    if (r.nroHashed && !r.nroHashKnown) {
        return std::string(app::text(K::valNroUnknown)) + " - " + sizeStr;
    }
    if (r.nroHashed && !r.nroSizeMatchesManifest) {
        return std::string(app::text(K::valNroCorrupt)) + " - " + sizeStr;
    }
    return std::string(app::text(K::valStructOk)) + " - " + sizeStr;
}

std::string formatGameData(const install::InstallationReport &r) {
    if (r.hadPathError || r.pathEscapeDetected) return app::text(K::valPathError);
    if (r.hadIoError && r.xexError == install::XexError::ReadError) return app::text(K::valReadError);
    if (!r.configExists && r.xexExists && r.gameDataDirExists) {
        return app::text(K::valMissingCfg);
    }
    if (!r.xexExists || !r.gameDataDirExists) return app::text(K::valDataIncomp);
    if (!r.xexStructValid) return app::text(K::valXexCorrupt);
    if (r.xexKnownUnsupported || !r.xexSupported) return app::text(K::valXexUnsup);
    if (r.xexHashed && !r.xexHashMatchesSupported) return app::text(K::valXexCorrupt);
    if (r.dataCoreFilesSizeMismatch > 0) return app::text(K::valDataCorrupt);
    if (r.dataCoreFilesMissing > 0 || r.dataDirsPresent < r.dataDirsChecked) {
        char buf[96];
        std::snprintf(buf, sizeof buf, "%s (%u/%u %s)", app::text(K::valDataIncomp),
                      r.dataDirsPresent, r.dataDirsChecked, app::text(K::valDirs));
        return buf;
    }
    char buf[128];
    if (r.xexHashed && r.xexHashMatchesSupported) {
        std::snprintf(buf, sizeof buf, "%s (%u/%u %s, %u/%u %s)", app::text(K::valMulti5Ok),
                      r.dataDirsPresent, r.dataDirsChecked, app::text(K::valDirs),
                      r.dataCoreFilesMatched, r.dataCoreFilesChecked, app::text(K::valCore));
    } else {
        std::snprintf(buf, sizeof buf, "%s (%u/%u %s)", app::text(K::valMulti5Unver),
                      r.dataDirsPresent, r.dataDirsChecked, app::text(K::valDirs));
    }
    return buf;
}

std::string formatCustomSongs(const install::InstallationReport &r) {
    char buf[96];
    const char *unit = r.customSongPackages == 1 ? app::text(K::valPackage) : app::text(K::valPackages);
    if (r.mergedCatalogExists) {
        std::snprintf(buf, sizeof buf, "%u %s (%s)", r.customSongPackages, unit,
                      app::text(K::valMerged));
    } else {
        std::snprintf(buf, sizeof buf, "%u %s", r.customSongPackages, unit);
    }
    return buf;
}

std::string formatSaves(const install::InstallationReport &r) {
    if (!r.savesFound) return app::text(K::valNotFound);
    char buf[96];
    std::snprintf(buf, sizeof buf, "%s (%u %s, %u %s)", app::text(K::valFound),
                  r.saveFileCount, r.saveFileCount == 1 ? app::text(K::valFile) : app::text(K::valFiles),
                  r.saveProfileCount,
                  r.saveProfileCount == 1 ? app::text(K::valProfile) : app::text(K::valProfiles));
    return buf;
}

std::string formatAchievements(const install::InstallationReport &r) {
    if (!r.achievementsFileExists) return app::text(K::valNotFound);
    return std::string(app::text(K::valFound)) + " (415607F7.toml, " +
           install::Manager::formatBytes(r.achievementsSize) + ")";
}

std::string formatSpace(const install::InstallationReport &r) {
    if (!r.freeSpaceKnown) return app::text(K::valUnavailable);
    return install::Manager::formatBytes(r.freeSpaceBytes) + " " + app::text(K::valFree);
}

std::string formatVerification(const StatusViewData &data) {
    if (data.verifying) {
        const auto &p = data.progress;
        const char *phaseText = app::text(K::valVerifying);
        switch (p.phase) {
        case install::VerificationPhase::Discovering: phaseText = app::text(K::valDiscovering); break;
        case install::VerificationPhase::HashingNro: phaseText = app::text(K::valHashNro); break;
        case install::VerificationPhase::HashingXex: phaseText = app::text(K::valHashXex); break;
        case install::VerificationPhase::CheckingData: phaseText = app::text(K::valCheckData); break;
        default: break;
        }
        char buf[96];
        std::snprintf(buf, sizeof buf, "%u%% - %s", p.percent(), phaseText);
        return buf;
    }
    const auto &r = data.report;
    if (r.wasCancelled) return app::text(K::valCancelled);
    if (r.hadPathError || r.pathEscapeDetected) return app::text(K::valPathError);
    if (r.hadIoError) return app::text(K::valReadError);
    if (r.verificationScope == install::VerificationScope::CorePartial) {
        return app::text(K::valCorePartial);
    }
    return app::text(K::valUnverified);
}

} // namespace

bool View::open() {
    if (SDL_Init(SDL_INIT_VIDEO))
        return false;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
    window = SDL_CreateWindow(app::text(K::title), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280,
                              720, 0);
    if (!window)
        return false;
    renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    return renderer && SDL_RenderSetLogicalSize(renderer, 1280, 720) == 0;
}
bool View::load(const unsigned char *data, size_t length) {
    for (auto &s : sprites) {
        if (length < 8)
            return false;
        unsigned short w, h;
        uint32_t n;
        memcpy(&w, data, 2);
        memcpy(&h, data + 2, 2);
        memcpy(&n, data + 4, 4);
        data += 8;
        length -= 8;
        if (!w || !h || w > 2048 || h > 1024 || n > length)
            return false;
        uLongf bytes = w * h * 4;
        auto *pixels = static_cast<Bytef *>(SDL_malloc(bytes));
        if (!pixels)
            return false;
        bool ok = uncompress(pixels, &bytes, data, n) == Z_OK && bytes == unsigned(w * h * 4);
        if (ok) {
            s = {SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, w, h), w,
                 h};
            ok = s.image && !SDL_UpdateTexture(s.image, nullptr, pixels, w * 4) &&
                 !SDL_SetTextureBlendMode(s.image, SDL_BLENDMODE_BLEND);
        }
        SDL_free(pixels);
        if (!ok)
            return false;
        data += n;
        length -= n;
    }
    return length == 0;
}
void View::close() {
    for (auto &s : sprites)
        if (s.image) {
            SDL_DestroyTexture(s.image);
            s = {};
        }
    if (renderer)
        SDL_DestroyRenderer(renderer);
    if (window)
        SDL_DestroyWindow(window);
    renderer = nullptr;
    window = nullptr;
    if (SDL_WasInit(0))
        SDL_Quit();
}
void View::put(A id, int x, int y, int w, int h, double angle, int color) {
    auto s = sprites[unsigned(id)];
    SDL_Rect rect{x, y, w ? w : s.w, h ? h : s.h};
    SDL_SetTextureColorMod(s.image, color >> 16, color >> 8, color);
    SDL_RenderCopyEx(renderer, s.image, nullptr, &rect, angle, nullptr, SDL_FLIP_NONE);
}
void View::label(K key, int x, int y, int maxWidth, int color, int height) {
    unsigned idx = unsigned(key);
    if (idx >= app::kSpriteKeyCount) {
        float scale = height ? float(height) / float(kFontLineHeight) : 0.9f;
        drawText(app::text(key), x, y - int(kFontLineHeight * scale) / 2, maxWidth, color, scale);
        return;
    }
    auto id = static_cast<A>(idx);
    auto s = sprites[unsigned(id)];
    int h = height ? height : s.h;
    int w = s.w * h / s.h;
    if (w > maxWidth) {
        h = h * maxWidth / w;
        w = maxWidth;
    }
    put(id, x, y - h / 2, w, h, 0, color);
}

int View::measureText(std::string_view text, float scale) const {
    float width = 0.0f;
    for (unsigned char c : text) {
        unsigned char ch = (c >= 32 && c <= 126) ? c : '?';
        width += kFontGlyphs[ch - 32].advance * scale;
    }
    return int(width + 0.5f);
}

void View::drawText(std::string_view text, int x, int y, int maxWidth, int color, float scale) {
    auto atlas = sprites[unsigned(A::font_noto)];
    if (!atlas.image || text.empty() || maxWidth <= 0)
        return;

    int rawW = measureText(text, scale);
    std::string rendered(text);
    if (rawW > maxWidth) {
        float fit = scale * (float(maxWidth) / float(rawW));
        if (fit >= scale * 0.78f) {
            scale = fit;
        } else {
            scale *= 0.78f;
            int ellW = measureText("...", scale);
            while (rendered.size() > 3 && measureText(rendered, scale) + ellW > maxWidth) {
                rendered.pop_back();
            }
            if (rendered.size() > 3) rendered += "...";
        }
    }

    SDL_SetTextureColorMod(atlas.image, (color >> 16) & 0xff, (color >> 8) & 0xff, color & 0xff);
    float penX = float(x);
    for (unsigned char c : rendered) {
        unsigned char ch = (c >= 32 && c <= 126) ? c : '?';
        const auto &g = kFontGlyphs[ch - 32];
        if (g.w > 0 && g.h > 0) {
            SDL_Rect src{g.x, g.y, g.w, g.h};
            SDL_Rect dst{int(penX + g.xoff * scale + 0.5f), int(y + g.yoff * scale + 0.5f),
                         std::max(1, int(g.w * scale + 0.5f)),
                         std::max(1, int(g.h * scale + 0.5f))};
            SDL_RenderCopy(renderer, atlas.image, &src, &dst);
        }
        penX += g.advance * scale;
    }
}

void View::drawInstallStatusModal(const Navigation &nav, K /*status*/, const StatusViewData &data) {
    const auto &r = data.report;
    put(A::panel, 118, 34, 1044, 594, -0.5);
    put(A::tape, 96, 12);
    put(A::tape, 1072, 534);

    // Header + status badge
    label(K::status, 236, 126, 390, ink, 38);
    auto badge = data.verifying ? A::update_yellow : stateBadge(r.state);
    put(badge, 668, 112, 28, 28);
    drawText(data.verifying ? app::text(K::valVerifying) : app::text(stateKey(r.state)), 704, 113,
             288, data.verifying ? amber : stateColor(r.state), 1.0f);
    put(A::rule, 236, 152, 756, 7);

    // 10 real data rows
    struct Row {
        K key;
        std::string value;
        int color;
    };
    Row rows[10] = {
        {K::fieldStatus, app::text(stateKey(r.state)), stateColor(r.state)},
        {K::fieldVersion, formatVersion(r), ink},
        {K::fieldPath, formatPath(r), ink},
        {K::fieldExec, formatExec(r), r.nroStructValid ? ink : red},
        {K::fieldData, formatGameData(r),
         (r.xexSupported && r.gameDataDirExists && r.dataCoreFilesSizeMismatch == 0 &&
          r.dataCoreFilesMissing == 0 && r.dataDirsPresent == r.dataDirsChecked)
             ? ink
             : red},
        {K::fieldSongs, formatCustomSongs(r), ink},
        {K::fieldSaves, formatSaves(r), ink},
        {K::fieldAwards, formatAchievements(r), ink},
        {K::fieldSpace, formatSpace(r), ink},
        {K::fieldVerify, formatVerification(data),
         data.verifying ? amber : (r.hadIoError || r.hadPathError ? red : ink)},
    };

    int rowY = 166;
    for (int i = 0; i < 10; ++i) {
        if ((i & 1) == 0) {
            SDL_SetRenderDrawColor(renderer, 33, 29, 25, 18);
            SDL_Rect stripe{234, rowY - 1, 760, 26};
            SDL_RenderFillRect(renderer, &stripe);
        }
        drawText(app::text(rows[i].key), 242, rowY, 200, red, 0.86f);
        drawText(rows[i].value, 452, rowY, 536, rows[i].color, 0.86f);
        rowY += 27;
    }

    // Progress bar or divider
    if (data.verifying) {
        unsigned pct = data.progress.percent();
        SDL_Rect track{236, 444, 756, 20};
        SDL_SetRenderDrawColor(renderer, 33, 29, 25, 45);
        SDL_RenderFillRect(renderer, &track);
        SDL_SetRenderDrawColor(renderer, 33, 29, 25, 180);
        SDL_RenderDrawRect(renderer, &track);
        int fillW = int((752u * pct) / 100u);
        if (fillW > 0) {
            SDL_Rect fill{238, 446, fillW, 16};
            SDL_SetRenderDrawColor(renderer, 157, 32, 29, 240);
            SDL_RenderFillRect(renderer, &fill);
        }
    } else {
        put(A::rule, 236, 456, 756, 5);
    }

    // Action buttons: Verify/Cancel, Refresh, Back
    const char *btnLabels[3] = {
        app::text(data.verifying ? K::actCancel : K::actVerify),
        app::text(K::actRefresh),
        app::text(K::back),
    };
    const int btnX[3] = {236, 572, 792};
    const int btnW[3] = {316, 200, 200};
    for (int i = 0; i < 3; ++i) {
        bool active = (nav.statusAction == i);
        if (active) {
            put(A::selected, btnX[i], 480, btnW[i], 48, -0.5);
            put(A::pick, btnX[i] - 18, 488, 30, 30, 8);
        } else {
            SDL_Rect box{btnX[i], 484, btnW[i], 40};
            SDL_SetRenderDrawColor(renderer, 33, 29, 25, 22);
            SDL_RenderFillRect(renderer, &box);
            SDL_SetRenderDrawColor(renderer, 33, 29, 25, 160);
            SDL_RenderDrawRect(renderer, &box);
        }
        int tw = measureText(btnLabels[i], 0.92f);
        int tx = btnX[i] + std::max(14, (btnW[i] - tw) / 2);
        drawText(btnLabels[i], tx, 492, btnW[i] - 24, active ? paper : ink, 0.92f);
    }
}

void View::drawSettingsModal(const Navigation &nav, const SettingsViewData &data) {
    put(A::panel, 118, 34, 1044, 594, -0.5);
    put(A::tape, 96, 12);
    put(A::tape, 1072, 534);

    // Header + status badge
    label(K::settings, 236, 126, 360, ink, 38);
    bool pending = data.hasPending();
    bool hasErr = data.loadFailed || data.messageIsError;
    A badge = hasErr ? A::error_red : (pending ? A::update_yellow : A::ready_green);
    K badgeKey = hasErr ? K::setErrorBadge : (pending ? K::setUnsavedBadge : K::setSavedBadge);
    int badgeCol = hasErr ? red : (pending ? amber : green);
    put(badge, 694, 112, 28, 28);
    drawText(app::text(badgeKey), 730, 113, 260, badgeCol, 1.0f);
    put(A::rule, 236, 152, 756, 7);

    const bool isMotionMode =
        settings::SettingsManager::controlModeSupportsMotion(data.draft.controlMode);
    K modeLabelKey = K::setModeController;
    K modeDescKey = K::setModeDescController;
    if (data.draft.controlMode == settings::ControlMode::GuitarStrumming) {
        modeLabelKey = K::setModeGuitar;
        modeDescKey = K::setModeDescGuitar;
    } else if (data.draft.controlMode == settings::ControlMode::GuitarTap) {
        modeLabelKey = K::setModeTap;
        modeDescKey = K::setModeDescTap;
    }
    std::string modeVal = std::string("< ") + app::text(modeLabelKey) + " >";
    std::string whammyVal =
        isMotionMode ? app::text(data.draft.motionWhammy ? K::setEnabled : K::setDisabled)
                     : app::text(K::setOffGuitarOnly);
    std::string starVal =
        isMotionMode ? app::text(data.draft.motionStarPower ? K::setEnabled : K::setDisabled)
                     : app::text(K::setOffGuitarOnly);
    std::string whammySensVal =
        data.motionSensitivity
            ? (std::string("< ") +
               settings::SettingsManager::formatSensitivityLabel(data.draft.whammySensitivityPct) +
               " >")
            : app::text(K::setSensLocked);
    std::string starSensVal =
        data.motionSensitivity
            ? (std::string("< ") +
               settings::SettingsManager::formatSensitivityLabel(
                   data.draft.starPowerSensitivityPct) +
               " >")
            : app::text(K::setSensLocked);
    std::string langVal =
        data.crossLanguageSaves
            ? (std::string("< ") + settings::SettingsManager::languageName(data.draft.languageId) +
               " >")
            : (std::string(settings::SettingsManager::languageName(data.draft.languageId)) +
               " - " + app::text(K::setLangLocked));

    struct SettingRow {
        K labelKey;
        std::string value;
        int valColor;
        bool editable;
    };
    SettingRow rows[6] = {
        {K::setControlMode, modeVal, isMotionMode ? green : ink, !data.loadFailed},
        {K::setMotionWhammy, whammyVal,
         (isMotionMode && data.draft.motionWhammy) ? green : ink, !data.loadFailed},
        {K::setWhammySens, whammySensVal,
         (data.motionSensitivity && data.draft.whammySensitivityPct != settings::kSensitivityDefaultPct)
             ? green
             : ink,
         !data.loadFailed && data.motionSensitivity},
        {K::setMotionStar, starVal,
         (isMotionMode && data.draft.motionStarPower) ? green : ink, !data.loadFailed},
        {K::setStarPowerSens, starSensVal,
         (data.motionSensitivity && data.draft.starPowerSensitivityPct != settings::kSensitivityDefaultPct)
             ? green
             : ink,
         !data.loadFailed && data.motionSensitivity},
        {K::setLanguage, langVal, data.crossLanguageSaves ? green : ink,
         !data.loadFailed && data.crossLanguageSaves},
    };

    const int rowY[6] = {160, 220, 256, 292, 328, 364};
    for (int i = 0; i < 6; ++i) {
        const int y = rowY[i];
        bool active = (nav.settingsRow == i);
        if (active) {
            put(A::selected, 234, y - 3, 758, 36, -0.3);
            put(A::pick, 206, y + 2, 26, 26, 8);
        } else {
            SDL_Rect box{236, y, 756, 30};
            SDL_SetRenderDrawColor(renderer, 33, 29, 25, (i & 1) ? 14 : 24);
            SDL_RenderFillRect(renderer, &box);
        }
        drawText(app::text(rows[i].labelKey), 252, y + 4, 250, active ? paper : red, 0.84f);
        drawText(rows[i].value, 514, y + 4, 464, active ? paper : rows[i].valColor, 0.82f);
        if (i == 0) {
            drawText(app::text(modeDescKey), 252, 196, 732, ink, 0.76f);
        }
    }

    put(A::rule, 236, 406, 756, 6);

    // Feedback / coupling / error banner
    K noteKey = K::unchanged;
    int noteColor = ink;
    if (data.hasMessage) {
        noteKey = data.messageKey;
        noteColor = data.messageIsError ? red : (data.messageIsOk ? green : amber);
    } else if (!data.independentMotion && isMotionMode &&
               data.draft.motionWhammy != data.draft.motionStarPower) {
        noteKey = K::setCoupledNote;
        noteColor = amber;
    } else if (pending) {
        noteKey = K::setPendingNote;
        noteColor = amber;
    } else {
        noteKey = K::unchanged;
        noteColor = ink;
    }
    drawText(app::text(noteKey), 240, 418, 748, noteColor, 0.84f);
    drawText(app::text(data.hasBackup ? K::setBackupReady : K::setBackupAuto),
             240, 446, 748, ink, 0.80f);

    // 5 Action buttons: Apply, Reset Sens., Discard, Restore Previous, Back
    const char *btnLabels[5] = {
        app::text(K::setApplyShort),
        app::text(K::setResetSensShort),
        app::text(K::setDiscardShort),
        app::text(K::setRestoreShort),
        app::text(K::back),
    };
    const int btnX[5] = {236, 376, 540, 672, 882};
    const int btnW[5] = {132, 156, 124, 202, 110};
    for (int i = 0; i < 5; ++i) {
        bool active = (nav.settingsRow == 6 && nav.settingsAction == i);
        if (active) {
            put(A::selected, btnX[i], 480, btnW[i], 46, -0.5);
            put(A::pick, btnX[i] - 16, 488, 28, 28, 8);
        } else {
            SDL_Rect box{btnX[i], 484, btnW[i], 38};
            SDL_SetRenderDrawColor(renderer, 33, 29, 25, 22);
            SDL_RenderFillRect(renderer, &box);
            SDL_SetRenderDrawColor(renderer, 33, 29, 25, 160);
            SDL_RenderDrawRect(renderer, &box);
        }
        int tw = measureText(btnLabels[i], 0.82f);
        int tx = btnX[i] + std::max(8, (btnW[i] - tw) / 2);
        drawText(btnLabels[i], tx, 493, btnW[i] - 14, active ? paper : ink, 0.82f);
    }
}

void View::drawCustomSongsModal(const Navigation &nav, const SongsViewData &data) {
    put(A::panel, 118, 34, 1044, 594, -0.5);
    put(A::tape, 96, 12);
    put(A::tape, 1072, 534);

    if (nav.songsMode == SongsSubmode::deleteConfirm) {
        label(K::songDelTitle, 236, 126, 620, red, 36);
        put(A::error_red, 920, 112, 28, 28);
        put(A::rule, 236, 152, 756, 7);

        if (nav.songIndex >= 0 && static_cast<size_t>(nav.songIndex) < data.library.songs.size()) {
            const auto &s = data.library.songs[static_cast<size_t>(nav.songIndex)];
            drawText(s.title, 242, 184, 744, ink, 1.15f);
            drawText(s.artist + (s.hasYear ? (" (" + s.year + ")") : ""), 242, 224, 744, red, 0.96f);
            std::string meta = "Folder: " + s.dirName + "   |   " +
                               install::Manager::formatBytes(s.sizeBytes) + "   |   " +
                               std::to_string(s.fileCount) + " files";
            drawText(meta, 242, 266, 744, ink, 0.86f);
        }
        put(A::rule, 236, 314, 756, 5);
        drawText(app::text(K::songDelWarn), 242, 342, 744, red, 0.92f);

        const char *btnLabels[2] = {app::text(K::songCancel), app::text(K::songConfirmDel)};
        const int btnX[2] = {296, 616};
        const int btnW[2] = {280, 280};
        for (int i = 0; i < 2; ++i) {
            bool active = (nav.deleteConfirmBtn == i);
            if (active) {
                put(A::selected, btnX[i], 458, btnW[i], 50, -0.5);
                put(A::pick, btnX[i] - 18, 466, 30, 30, 8);
            } else {
                SDL_Rect box{btnX[i], 462, btnW[i], 42};
                SDL_SetRenderDrawColor(renderer, 33, 29, 25, 22);
                SDL_RenderFillRect(renderer, &box);
                SDL_SetRenderDrawColor(renderer, 33, 29, 25, 160);
                SDL_RenderDrawRect(renderer, &box);
            }
            int tw = measureText(btnLabels[i], 0.92f);
            int tx = btnX[i] + std::max(12, (btnW[i] - tw) / 2);
            drawText(btnLabels[i], tx, 472, btnW[i] - 24, active ? paper : (i == 1 ? red : ink), 0.92f);
        }
        return;
    }

    if (nav.songsMode == SongsSubmode::transfer) {
        const auto &t = data.transfer;
        label(K::songTransfer, 236, 126, 420, ink, 38);
        bool busy = (t.phase == songs::TransferPhase::Receiving ||
                     t.phase == songs::TransferPhase::Validating);
        A badge = !t.running ? A::error_red : (busy ? A::update_yellow : A::ready_green);
        K bKey = !t.running ? K::songServerOff : (busy ? K::songServerBusy : K::songServerOn);
        int bCol = !t.running ? red : (busy ? amber : green);
        put(badge, 676, 112, 28, 28);
        drawText(app::text(bKey), 712, 113, 280, bCol, 0.96f);
        put(A::rule, 236, 152, 756, 7);

        drawText(app::text(K::songTransferNote), 240, 170, 748, ink, 0.88f);

        std::string url = t.running && !t.ipAddress.empty() && t.port > 0
                              ? ("http://" + t.ipAddress + ":" + std::to_string(t.port))
                              : app::text(K::valUnavailable);
        std::string code = t.running && !t.sessionCode.empty() ? t.sessionCode : "------";

        SDL_SetRenderDrawColor(renderer, 33, 29, 25, 24);
        SDL_Rect urlBox{236, 206, 756, 46};
        SDL_RenderFillRect(renderer, &urlBox);
        drawText(app::text(K::songUrlLabel), 252, 217, 210, red, 0.92f);
        drawText(url, 474, 215, 504, green, 1.04f);

        SDL_SetRenderDrawColor(renderer, 33, 29, 25, 16);
        SDL_Rect codeBox{236, 260, 756, 46};
        SDL_RenderFillRect(renderer, &codeBox);
        drawText(app::text(K::songCodeLabel), 252, 271, 210, red, 0.92f);
        drawText(code, 474, 269, 504, ink, 1.12f);

        drawText(app::text(K::songProgLabel), 240, 326, 220, red, 0.88f);
        std::string statusLine = t.lastMessage.empty() ? app::text(K::songServerOff) : t.lastMessage;
        if (t.phase == songs::TransferPhase::Receiving && t.bytesTotal > 0) {
            char pbuf[128];
            std::snprintf(pbuf, sizeof pbuf, "Receiving %u%% (%s / %s)", t.percent(),
                          install::Manager::formatBytes(t.bytesReceived).c_str(),
                          install::Manager::formatBytes(t.bytesTotal).c_str());
            statusLine = pbuf;
        }
        int msgCol = t.lastWasError ? red
                     : (t.phase == songs::TransferPhase::Installed ? green
                        : (busy ? amber : ink));
        drawText(statusLine, 240, 356, 748, msgCol, 0.90f);

        // Progress bar
        unsigned pct = (t.phase == songs::TransferPhase::Installed) ? 100u : t.percent();
        SDL_Rect track{236, 396, 756, 22};
        SDL_SetRenderDrawColor(renderer, 33, 29, 25, 45);
        SDL_RenderFillRect(renderer, &track);
        SDL_SetRenderDrawColor(renderer, 33, 29, 25, 180);
        SDL_RenderDrawRect(renderer, &track);
        int fillW = int((752u * pct) / 100u);
        if (fillW > 0) {
            SDL_Rect fill{238, 398, fillW, 18};
            SDL_SetRenderDrawColor(renderer, t.lastWasError ? 157 : 36, t.lastWasError ? 32 : 107,
                                   t.lastWasError ? 29 : 53, 235);
            SDL_RenderFillRect(renderer, &fill);
        }

        if (t.installedCount > 0) {
            char ibuf[128];
            std::snprintf(ibuf, sizeof ibuf, "Installed this session: %u   |   Last: %s - %s",
                          t.installedCount, t.lastTitle.c_str(), t.lastArtist.c_str());
            drawText(ibuf, 240, 430, 748, green, 0.84f);
        }

        // Stop Server & Back button
        put(A::selected, 416, 478, 396, 48, -0.5);
        put(A::pick, 398, 486, 30, 30, 8);
        const char *stopLbl = app::text(K::songStopBtn);
        int tw = measureText(stopLbl, 0.92f);
        drawText(stopLbl, 416 + std::max(14, (396 - tw) / 2), 490, 372, paper, 0.92f);
        return;
    }

    // Submode 0: Song Library + Details + Actions
    label(K::songs, 236, 126, 360, ink, 38);
    char countBuf[96];
    std::snprintf(countBuf, sizeof countBuf, "%zu %s (%s)", data.library.songs.size(),
                  data.library.songs.size() == 1 ? app::text(K::valPackage) : app::text(K::valPackages),
                  install::Manager::formatBytes(data.library.totalSizeBytes).c_str());
    drawText(countBuf, 614, 114, 376, red, 0.92f);
    put(A::rule, 236, 152, 756, 7);

    const size_t total = data.library.songs.size();
    if (total == 0) {
        drawText(app::text(K::songEmpty), 244, 240, 740, ink, 1.0f);
        drawText(app::text(K::songTransferNote), 244, 282, 740, amber, 0.88f);
    } else {
        constexpr size_t kVisible = 6;
        size_t sel = std::min(static_cast<size_t>(std::max(0, nav.songIndex)), total - 1);
        size_t first = 0;
        if (sel >= kVisible) first = sel - kVisible + 1;
        if (first + kVisible > total && total > kVisible) first = total - kVisible;
        size_t count = std::min(kVisible, total - first);

        int y = 166;
        for (size_t i = 0; i < count; ++i) {
            size_t idx = first + i;
            const auto &s = data.library.songs[idx];
            bool active = (idx == sel);
            if (active) {
                put(A::selected, 234, y - 2, 758, 36, -0.2);
                put(A::pick, 206, y + 2, 28, 28, 8);
            } else if ((i & 1) == 0) {
                SDL_SetRenderDrawColor(renderer, 33, 29, 25, 18);
                SDL_Rect stripe{236, y, 756, 32};
                SDL_RenderFillRect(renderer, &stripe);
            }
            drawText(s.title, 246, y + 5, 340, active ? paper : ink, 0.88f);
            drawText(s.artist, 596, y + 5, 250, active ? paper : red, 0.84f);
            std::string sz = install::Manager::formatBytes(s.sizeBytes);
            int szW = measureText(sz, 0.82f);
            drawText(sz, 982 - szW, y + 6, 120, active ? paper : ink, 0.82f);
            y += 35;
        }

        // Selected Song Details strip
        const auto &cur = data.library.songs[sel];
        put(A::rule, 236, 382, 756, 5);
        char det1[160];
        std::snprintf(det1, sizeof det1, "%s (%zu/%zu): %s - %s%s", app::text(K::songDetails),
                      sel + 1, total, cur.title.c_str(), cur.artist.c_str(),
                      cur.hasYear ? (" (" + cur.year + ")").c_str() : "");
        drawText(det1, 240, 394, 748, ink, 0.84f);

        char det2[180];
        std::snprintf(det2, sizeof det2, "ID: %s  |  Folder: %s  |  %u %s  |  %s",
                      cur.songId.c_str(), cur.dirName.c_str(), cur.fileCount,
                      app::text(K::valFiles),
                      (cur.hasChart && cur.hasAudio) ? "Chart + Audio" : "Incomplete");
        drawText(det2, 240, 420, 748, red, 0.80f);
    }

    // Status message or controls hint
    if (data.hasMessage && !data.messageText.empty()) {
        int col = data.messageIsError ? red : (data.messageIsOk ? green : amber);
        drawText(data.messageText, 240, 448, 748, col, 0.84f);
    } else {
        drawText(app::text(K::songHintNav), 240, 448, 748, ink, 0.80f);
    }

    // 4 Action buttons: Transfer Songs, Delete Song, Refresh, Back
    const char *btnLabels[4] = {
        app::text(K::songTransfer),
        app::text(K::songDelete),
        app::text(K::actRefresh),
        app::text(K::back),
    };
    const int btnX[4] = {236, 466, 676, 848};
    const int btnW[4] = {218, 198, 160, 144};
    for (int i = 0; i < 4; ++i) {
        bool active = (nav.songsAction == i);
        if (active) {
            put(A::selected, btnX[i], 480, btnW[i], 48, -0.5);
            put(A::pick, btnX[i] - 18, 488, 30, 30, 8);
        } else {
            SDL_Rect box{btnX[i], 484, btnW[i], 40};
            SDL_SetRenderDrawColor(renderer, 33, 29, 25, 22);
            SDL_RenderFillRect(renderer, &box);
            SDL_SetRenderDrawColor(renderer, 33, 29, 25, 160);
            SDL_RenderDrawRect(renderer, &box);
        }
        int tw = measureText(btnLabels[i], 0.86f);
        int tx = btnX[i] + std::max(10, (btnW[i] - tw) / 2);
        drawText(btnLabels[i], tx, 493, btnW[i] - 18, active ? paper : ink, 0.86f);
    }
}

void View::drawUpdatesModal(const Navigation &nav, const UpdatesViewData &data) {
    put(A::panel, 118, 34, 1044, 594, -0.5);
    put(A::tape, 96, 12);
    put(A::tape, 1072, 534);

    // Header + overall badge
    label(K::updTitle, 236, 126, 360, ink, 38);
    auto statusBadgeColor = [&](update::UpdateStatus st) -> int {
        switch (st) {
        case update::UpdateStatus::UpToDate: return green;
        case update::UpdateStatus::UpdateAvailable: return amber;
        case update::UpdateStatus::UnableToCheck:
        case update::UpdateStatus::IncompatibleUpdate: return red;
        default: return ink;
        }
    };
    auto statusKeyFor = [&](update::UpdateStatus st) -> K {
        switch (st) {
        case update::UpdateStatus::UpToDate: return K::updUpToDate;
        case update::UpdateStatus::UpdateAvailable: return K::updAvailable;
        case update::UpdateStatus::UnknownInstalledVersion: return K::updUnknownVer;
        case update::UpdateStatus::UnableToCheck: return K::updUnableCheck;
        case update::UpdateStatus::UpdateUnavailable: return K::updUnavailable;
        case update::UpdateStatus::IncompatibleUpdate: return K::updIncompatible;
        default: return K::valUnverified;
        }
    };

    A hdrBadge = data.busy
                     ? A::update_yellow
                     : (data.restartReady
                            ? A::ready_green
                            : (data.messageIsError
                                   ? A::error_red
                                   : (data.hasCheck &&
                                              data.report.launcher.status ==
                                                  update::UpdateStatus::UpdateAvailable
                                          ? A::update_yellow
                                          : A::ready_green)));
    std::string hdrText = data.busy
                              ? (data.checking ? app::text(K::updChecking)
                                               : app::text(K::updDownloading))
                              : (data.restartReady
                                     ? app::text(K::updRestart)
                                     : (data.hasCheck
                                            ? app::text(statusKeyFor(data.report.launcher.status))
                                            : app::text(K::updTitle)));
    int hdrCol = data.busy ? amber : (data.messageIsError ? red : (data.restartReady ? green : ink));
    put(hdrBadge, 650, 112, 28, 28);
    drawText(hdrText, 686, 113, 306, hdrCol, 0.92f);
    put(A::rule, 236, 152, 756, 7);

    // Section 1: GH3-NS (top box)
    SDL_Rect gh3Box{236, 166, 756, 112};
    SDL_SetRenderDrawColor(renderer, 33, 29, 25, 20);
    SDL_RenderFillRect(renderer, &gh3Box);
    SDL_SetRenderDrawColor(renderer, 33, 29, 25, 110);
    SDL_RenderDrawRect(renderer, &gh3Box);
    drawText(app::text(K::updGh3Header), 250, 173, 240, red, 0.96f);
    if (data.hasCheck) {
        const auto &g = data.report.gh3;
        std::string gStatus = app::text(statusKeyFor(g.status));
        drawText(gStatus, 540, 173, 438, statusBadgeColor(g.status), 0.90f);
        std::string gVer = std::string(app::text(K::updInstalled)) + ": " +
                           (g.installedVersion.empty() ? app::text(K::valUnknown)
                                                       : g.installedVersion) +
                           "   |   " + app::text(K::updLatest) + ": " +
                           (g.latestVersion.empty() ? "-" : g.latestVersion);
        drawText(gVer, 250, 204, 728, ink, 0.84f);
        std::string gNotes = g.releaseNotes.empty() ? g.statusDetail : g.releaseNotes;
        drawText(std::string(app::text(K::updNotes)) + ": " + gNotes, 250, 228, 728, ink, 0.78f);
        std::string instLine = std::string(app::text(K::updInstallerReq)) + " " +
                               (g.installerUrl.empty() ? update::kOfficialInstallerUrl
                                                       : g.installerUrl);
        drawText(instLine, 250, 252, 728, amber, 0.76f);
    } else {
        drawText(app::text(K::updIdleHint), 250, 212, 728, ink, 0.84f);
    }

    // Section 2: GH3-NS Launcher (middle box)
    SDL_Rect lnBox{236, 286, 756, 112};
    SDL_SetRenderDrawColor(renderer, 33, 29, 25, 20);
    SDL_RenderFillRect(renderer, &lnBox);
    SDL_SetRenderDrawColor(renderer, 33, 29, 25, 110);
    SDL_RenderDrawRect(renderer, &lnBox);
    drawText(app::text(K::updLauncherHeader), 250, 293, 280, red, 0.96f);
    std::string instLnVer = data.installedLauncherVersion.empty() ? update::kLauncherVersion
                                                                  : data.installedLauncherVersion;
    if (data.hasCheck) {
        const auto &l = data.report.launcher;
        std::string lStatus = data.restartReady ? app::text(K::updReadyRestart)
                                                : app::text(statusKeyFor(l.status));
        int lCol = data.restartReady ? green : statusBadgeColor(l.status);
        drawText(lStatus, 540, 293, 438, lCol, 0.90f);
        std::string lVer = std::string(app::text(K::updInstalled)) + ": " + instLnVer +
                           "   |   " + app::text(K::updLatest) + ": " +
                           (l.latestVersion.empty() ? "-" : l.latestVersion);
        drawText(lVer, 250, 324, 728, ink, 0.84f);
        std::string lNotes = l.releaseNotes.empty() ? l.statusDetail : l.releaseNotes;
        drawText(std::string(app::text(K::updNotes)) + ": " + lNotes, 250, 348, 728, ink, 0.78f);
        if (!l.statusDetail.empty()) {
            drawText(l.statusDetail, 250, 372, 728, lCol, 0.78f);
        }
    } else {
        drawText(std::string(app::text(K::updInstalled)) + ": " + instLnVer, 250, 326, 728, ink,
                 0.86f);
        drawText(app::text(K::updIdleHint), 250, 354, 728, ink, 0.82f);
    }

    // Progress bar / feedback banner
    if (data.busy || data.restartReady) {
        std::string phaseLine;
        unsigned pct = 0;
        if (data.checking) {
            phaseLine = app::text(K::updChecking);
            pct = 25;
        } else if (data.restartReady) {
            phaseLine = app::text(K::updReadyRestart);
            pct = 100;
        } else {
            switch (data.progress.phase) {
            case update::InstallPhase::Downloading: {
                char pb[128];
                std::snprintf(pb, sizeof pb, "%s %u%% (%s / %s)", app::text(K::updDownloading),
                              data.progress.percent(),
                              install::Manager::formatBytes(data.progress.bytesDownloaded).c_str(),
                              install::Manager::formatBytes(data.progress.bytesTotal).c_str());
                phaseLine = pb;
                pct = data.progress.percent();
                break;
            }
            case update::InstallPhase::Verifying:
                phaseLine = app::text(K::updVerifying);
                pct = 90;
                break;
            case update::InstallPhase::BackingUp:
            case update::InstallPhase::Installing:
                phaseLine = app::text(K::updInstalling);
                pct = 96;
                break;
            default:
                phaseLine = app::text(K::updDownloading);
                pct = data.progress.percent();
                break;
            }
        }
        drawText(phaseLine, 240, 408, 748, data.restartReady ? green : amber, 0.84f);
        SDL_Rect track{236, 436, 756, 20};
        SDL_SetRenderDrawColor(renderer, 33, 29, 25, 45);
        SDL_RenderFillRect(renderer, &track);
        SDL_SetRenderDrawColor(renderer, 33, 29, 25, 180);
        SDL_RenderDrawRect(renderer, &track);
        int fillW = int((752u * pct) / 100u);
        if (fillW > 0) {
            SDL_Rect fill{238, 438, fillW, 16};
            SDL_SetRenderDrawColor(renderer, data.restartReady ? 36 : 157,
                                   data.restartReady ? 107 : 32, data.restartReady ? 53 : 29, 235);
            SDL_RenderFillRect(renderer, &fill);
        }
    } else if (data.hasMessage && !data.messageText.empty()) {
        int col = data.messageIsError ? red : (data.messageIsOk ? green : amber);
        drawText(data.messageText, 240, 424, 748, col, 0.88f);
    }

    // 3 Action buttons: Check for Updates (or Cancel), Download & Install (or Restart), Back
    const char *btnLabels[3] = {
        app::text(data.busy ? K::updCancel : K::updCheck),
        app::text(data.restartReady ? K::updRestart : K::updInstall),
        app::text(K::back),
    };
    bool installEnabled =
        !data.busy &&
        (data.restartReady || (data.hasCheck && data.report.launcher.directInstallSupported &&
                               data.report.launcher.status == update::UpdateStatus::UpdateAvailable));
    const int btnX[3] = {236, 514, 816};
    const int btnW[3] = {264, 288, 176};
    for (int i = 0; i < 3; ++i) {
        bool active = (nav.updatesAction == i);
        bool dim = (i == 1 && !installEnabled);
        if (active) {
            put(A::selected, btnX[i], 480, btnW[i], 48, -0.5);
            put(A::pick, btnX[i] - 18, 488, 30, 30, 8);
        } else {
            SDL_Rect box{btnX[i], 484, btnW[i], 40};
            SDL_SetRenderDrawColor(renderer, 33, 29, 25, dim ? 10 : 22);
            SDL_RenderFillRect(renderer, &box);
            SDL_SetRenderDrawColor(renderer, 33, 29, 25, dim ? 90 : 160);
            SDL_RenderDrawRect(renderer, &box);
        }
        int tw = measureText(btnLabels[i], 0.88f);
        int tx = btnX[i] + std::max(10, (btnW[i] - tw) / 2);
        int col = active ? paper : (i == 1 && data.restartReady ? green : (dim ? amber : ink));
        drawText(btnLabels[i], tx, 493, btnW[i] - 18, col, 0.88f);
    }
}

void View::drawAchievementsModal(const Navigation &nav, const AchievementsViewData &data) {
    put(A::panel, 118, 34, 1044, 594, -0.5);
    put(A::tape, 96, 12);
    put(A::tape, 1072, 534);

    const auto &rep = data.report;
    label(K::achTitle, 236, 126, 300, ink, 38);

    // Header badge + summary stats
    using AS = achievements::AchievementsState;
    A hdrBadge = (rep.state == AS::Ready)
                     ? A::ready_green
                     : ((rep.state == AS::MetadataMissing) ? A::update_yellow : A::error_red);
    int hdrCol = (rep.state == AS::Ready)
                     ? green
                     : ((rep.state == AS::MetadataMissing) ? amber : red);
    std::string summary;
    if (rep.progressUnknown) {
        summary = app::text(K::achProgressUnknown);
    } else if (rep.state == AS::Ready) {
        char buf[96];
        std::snprintf(buf, sizeof buf, "%u / %u (%u%%)  |  %uG / %uG", rep.unlockedCount,
                      rep.totalCount, rep.progressPercent, rep.earnedGamerscore,
                      rep.totalGamerscore);
        summary = buf;
    } else if (rep.state == AS::MetadataMissing) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%u unlocked (no names.toml)", rep.unlockedCount);
        summary = buf;
    } else {
        summary = achievements::AchievementsManager::stateLabel(rep.state);
    }
    put(hdrBadge, 514, 112, 26, 26);
    drawText(summary, 548, 113, 444, hdrCol, 0.88f);
    put(A::rule, 236, 150, 756, 7);

    // Compact progress bar (when metadata & progress valid)
    unsigned barPct = (rep.state == AS::Ready && !rep.progressUnknown) ? rep.progressPercent : 0u;
    SDL_Rect track{236, 162, 756, 12};
    SDL_SetRenderDrawColor(renderer, 33, 29, 25, 40);
    SDL_RenderFillRect(renderer, &track);
    SDL_SetRenderDrawColor(renderer, 33, 29, 25, 140);
    SDL_RenderDrawRect(renderer, &track);
    int fillW = int((752u * barPct) / 100u);
    if (fillW > 0) {
        SDL_Rect fill{238, 164, fillW, 8};
        SDL_SetRenderDrawColor(renderer, 36, 107, 53, 235);
        SDL_RenderFillRect(renderer, &fill);
    }

    // 3 Filter tabs: All / Unlocked / Locked
    std::string tabAll = std::string(app::text(K::achFilterAll)) + " (" +
                         std::to_string(rep.items.size()) + ")";
    std::string tabUnl = std::string(app::text(K::achFilterUnlocked)) + " (" +
                         std::to_string(rep.unlockedCount) + ")";
    std::string tabLck = std::string(app::text(K::achFilterLocked)) + " (" +
                         std::to_string(rep.lockedCount) + ")";
    const std::string tabs[3] = {tabAll, tabUnl, tabLck};
    const int tabX[3] = {236, 492, 748};
    const int tabW[3] = {244, 244, 244};
    for (int i = 0; i < 3; ++i) {
        bool active = (nav.achFilter == i);
        if (active) {
            put(A::selected, tabX[i], 180, tabW[i], 36, -0.3);
        } else {
            SDL_Rect box{tabX[i], 182, tabW[i], 32};
            SDL_SetRenderDrawColor(renderer, 33, 29, 25, 18);
            SDL_RenderFillRect(renderer, &box);
            SDL_SetRenderDrawColor(renderer, 33, 29, 25, 120);
            SDL_RenderDrawRect(renderer, &box);
        }
        int tw = measureText(tabs[i], 0.84f);
        int tx = tabX[i] + std::max(8, (tabW[i] - tw) / 2);
        drawText(tabs[i], tx, 187, tabW[i] - 16, active ? paper : ink, 0.84f);
    }

    // Scrollable 6-row achievement list
    const size_t n = data.filteredIndices.size();
    constexpr int kRows = 6;
    if (n == 0) {
        const char *emptyMsg = rep.items.empty()
                                   ? (rep.detail.empty() ? app::text(K::achNoData)
                                                         : rep.detail.c_str())
                                   : app::text(K::achEmptyFilter);
        drawText(emptyMsg, 244, 286, 740,
                 (rep.state == AS::MetadataInvalid || rep.state == AS::ProgressInvalid ||
                  rep.state == AS::InstallNotFound)
                     ? red
                     : amber,
                 0.94f);
    } else {
        int sel = std::clamp(nav.achIndex, 0, int(n) - 1);
        int top = std::max(0, std::min(sel - 2, int(n) - kRows));
        int y = 224;
        for (int row = 0; row < kRows && top + row < int(n); ++row) {
            int idx = top + row;
            const auto &a = rep.items[data.filteredIndices[size_t(idx)]];
            bool active = (idx == sel);
            if (active) {
                put(A::selected, 234, y - 2, 758, 34, -0.2);
                put(A::pick, 208, y + 3, 24, 24, 8);
            } else {
                SDL_Rect box{236, y, 756, 30};
                SDL_SetRenderDrawColor(renderer, 33, 29, 25, (row & 1) ? 12 : 22);
                SDL_RenderFillRect(renderer, &box);
            }
            // Existing generic badge icon for Unlocked vs Locked
            put(a.unlocked ? A::ready_green : A::update_yellow, 244, y + 6, 18, 18);

            drawText(a.displayLabel(), 270, y + 4, 410, active ? paper : (a.unlocked ? ink : amber),
                     0.82f);

            std::string gsStr = a.unknownMetadata ? "-" : (std::to_string(a.gamerscore) + "G");
            drawText(gsStr, 690, y + 4, 68, active ? paper : red, 0.80f);

            std::string stStr =
                a.unlocked
                    ? (a.unlockedDate.empty() ? std::string(app::text(K::achUnlocked))
                                              : (std::string(app::text(K::achUnlocked)) + " " +
                                                 a.unlockedDate))
                    : std::string(app::text(K::achLocked));
            drawText(stStr, 764, y + 4, 220,
                     active ? paper : (a.unlocked ? green : ink), 0.78f);
            y += 34;
        }
    }

    put(A::rule, 236, 430, 756, 5);

    // Selected achievement details strip (bottom)
    if (n > 0) {
        int sel = std::clamp(nav.achIndex, 0, int(n) - 1);
        const auto &cur = rep.items[data.filteredIndices[size_t(sel)]];
        drawText(cur.displayDescription(), 240, 442, 748, ink, 0.84f);

        char meta[180];
        std::string dateInfo =
            cur.unlocked ? (cur.unlockedDate.empty() ? "Unlocked (date unknown)"
                                                     : ("Unlocked " + cur.unlockedDate))
                         : "Locked";
        std::snprintf(meta, sizeof meta, "ID: %u  |  %uG  |  %s%s", cur.id, cur.gamerscore,
                      dateInfo.c_str(),
                      (cur.isSecret && !cur.unlocked) ? "  |  Secret" : "");
        drawText(meta, 240, 470, 748, cur.unlocked ? green : red, 0.80f);
    } else if (!rep.detail.empty()) {
        drawText(rep.detail, 240, 446, 748, hdrCol, 0.84f);
    }

    drawText(app::text(K::achHintNav), 240, 500, 748, ink, 0.78f);
}

void View::draw(const Navigation &nav, K status, bool checking, const StatusViewData *statusData,
                const SettingsViewData *settingsData, const SongsViewData *songsData,
                const UpdatesViewData *updatesData, const AchievementsViewData *achData) {
    SDL_SetRenderDrawColor(renderer, 22, 21, 20, 255);
    SDL_RenderClear(renderer);
    put(A::bg, 0, 0);
    put(A::logo, 47, 9);
    put(A::strip, 127, 125, 397, 48, -1);
    label(K::subtitle, 174, 148, 346, ink);
    for (int i = 0; i < 8; i++) {
        int y = 220 + 56 * i;
        if (nav.selected == i) {
            put(A::selected, 84, y - 30, 500, 60, -1);
            put(A::tape, 535, y - 46, 61, 61, 90);
            put(A::pick, 45, y - 22, 43, 43, 6);
        }
        label(labels[i], 122, y, 420, paper);
    }
    put(A::panel, 683, 68, 534, 536, 1);
    put(A::hero, 712, 97, 476, 218, 1);
    put(A::tape, 653, 49);
    put(A::tape, 1139, 49, 108, 108, 90);
    put(A::tape, 1148, 531, 89, 89);

    bool hasReport = statusData && statusData->hasReport;
    bool verifying = statusData && statusData->verifying;
    bool unverified = hasReport && statusData->report.state == install::InstallState::Unverified &&
                      status != K::notApp && status != K::noNext;
    bool unknownBuild = hasReport && statusData->report.state == install::InstallState::UnknownBuild &&
                        status != K::notApp && status != K::noNext;
    bool valid = status == K::ready && !unknownBuild;
    A badge = verifying                      ? A::update_yellow
              : valid                        ? A::ready_green
              : (unverified || unknownBuild) ? A::update_yellow
                                             : A::error_red;
    put(badge, 726, 351, 29, 29);
    if (verifying) {
        drawText(formatVerification(*statusData), 769, 352, 412, amber, 0.95f);
    } else if (valid) {
        label(K::verified, 769, 363, 412, ink);
    } else if (unknownBuild) {
        if (hasReport && !statusData->report.nroNacpVersion.empty()) {
            drawText("GH3-NS  " + statusData->report.nroNacpVersion, 726, 536, 438, ink, 0.95f);
        } else {
            drawText(app::text(K::stateUnknownBuild), 726, 536, 438, amber, 0.95f);
        }
    } else if (unverified) {
        drawText(app::text(K::valFastCheck), 769, 350, 412, amber, 1.05f);
    } else if (unknownBuild) {
        drawText(app::text(K::stateUnknownBuild), 769, 350, 412, amber, 1.05f);
    } else {
        label(K::checkFailed, 769, 363, 412, ink);
    }
    put(A::rule, 726, 400, 435, 7);
    label(labels[nav.selected], 726, 444, 433, red);
    label(hints[nav.selected], 726, 488, 438, ink);
    if (verifying) {
        unsigned pct = statusData->progress.percent();
        SDL_Rect track{726, 536, 435, 16};
        SDL_SetRenderDrawColor(renderer, 33, 29, 25, 45);
        SDL_RenderFillRect(renderer, &track);
        int fw = int((435u * pct) / 100u);
        if (fw > 0) {
            SDL_Rect fill{726, 536, fw, 16};
            SDL_SetRenderDrawColor(renderer, 157, 32, 29, 235);
            SDL_RenderFillRect(renderer, &fill);
        }
    } else if (valid) {
        if (hasReport && !statusData->report.verifiedBuildId.empty()) {
            drawText("GH3-NS  " + statusData->report.verifiedBuildId, 726, 536, 438, ink, 0.95f);
        } else {
            label(K::detected, 726, 548, 438, ink);
        }
    } else if (unknownBuild) {
        if (hasReport && !statusData->report.nroNacpVersion.empty()) {
            drawText("GH3-NS  " + statusData->report.nroNacpVersion, 726, 536, 438, ink, 0.95f);
        } else {
            drawText(app::text(K::stateUnknownBuild), 726, 536, 438, amber, 0.95f);
        }
    } else if (unverified) {
        drawText(app::text(K::valVerifyFirst), 726, 536, 438, ink, 0.88f);
    } else if (hasReport && status != K::notApp && status != K::noNext && status != K::failed) {
        drawText(app::text(stateKey(statusData->report.state)), 726, 536, 438,
                 stateColor(statusData->report.state), 0.95f);
    } else {
        label(status, 726, 548, 438, ink);
    }

    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    auto shade = [&](SDL_Rect r, int alpha) {
        SDL_SetRenderDrawColor(renderer, 10, 9, 8, alpha);
        SDL_RenderFillRect(renderer, &r);
    };
    shade({0, 650, 1280, 70}, 203);
    put(A::strip, -50, 650, 351, 82, 1);
    if (std::string_view(update::kLauncherVersion) == "1.0.0") {
        label(K::version, 46, 685, 222, ink);
    } else {
        drawText(std::string("VERSION  ") + update::kLauncherVersion, 46, 672, 222, ink, 0.96f);
    }
    auto hint = [&](A button, K key, int x, int width) {
        put(button, x, 669);
        label(key, x + 43, 685, width, paper);
    };
    bool canLaunch = (valid || unverified);
    if (!nav.detail || (nav.selected == 0 && canLaunch) || nav.selected == 1 || nav.selected == 2 ||
        nav.selected == 3 || nav.selected == 4 || nav.selected == 5 || nav.selected == 6)
        hint(A::button_a, nav.detail && nav.selected == 0 && canLaunch ? K::confirm : K::select,
             401, 131);
    hint(A::button_b, K::back, 589, 100);
    hint(A::button_x, K::refresh, 739, 125);
    hint(A::button_y, K::metrics, 909, 128);
    hint(A::button_plus, K::quit, 1110, 94);

    bool preLaunch = statusData && statusData->preLaunchVerifying;
    if (nav.detail || !nav.connected || checking || preLaunch) {
        shade({0, 0, 1280, 650}, 182);
        if (nav.connected && !checking && !preLaunch && nav.detail && nav.selected == 1 && hasReport) {
            drawInstallStatusModal(nav, status, *statusData);
            return;
        }
        if (nav.connected && !checking && !preLaunch && nav.detail && nav.selected == 2 && settingsData) {
            drawSettingsModal(nav, *settingsData);
            return;
        }
        if (nav.connected && !checking && !preLaunch && nav.detail && nav.selected == 3 && songsData) {
            drawCustomSongsModal(nav, *songsData);
            return;
        }
        if (nav.connected && !checking && !preLaunch && nav.detail && nav.selected == 4 && updatesData) {
            drawUpdatesModal(nav, *updatesData);
            return;
        }
        if (nav.connected && !checking && !preLaunch && nav.detail && nav.selected == 5 && achData) {
            drawAchievementsModal(nav, *achData);
            return;
        }
        if (nav.connected && !checking && !preLaunch && nav.detail && nav.selected == 6) {
            const auto &r = backupData;
            put(A::panel, 160, 58, 960, 550, -1);
            put(A::tape, 148, 44);
            label(K::backup, 232, 128, 810, ink, 40);
            put(A::rule, 230, 151, 810, 8);
            auto row = [&](K k, int x, int y, int color = ink) {
                drawText(app::text(k), x, y, 800, color, 0.94f);
            };
            row(K::bInstall, 230, 171, red);
            drawText(r.root, 410, 171, 620, ink, 0.94f);
            row(K::bUser, 230, 211, red);
            row(K::bLast, 620, 211, red);
            K category[] = {K::bSave, K::bAchievements, K::bSettings};
            for (int i = 0; i < 3; ++i) {
                row(category[i], 230, 249 + i * 36);
                drawText(app::text((r.categories & (1 << i)) ? K::bAvailable : K::bNone), 435,
                         249 + i * 36, 170, ink, 0.86f);
            }
            auto field = [&](K k, int y, const std::string &value) {
                drawText(app::text(k), 620, y, 194, ink, 0.86f);
                drawText(value, 824, y, 222, ink, 0.86f);
            };
            field(K::bDate, 249, r.available ? r.date : "-");
            field(K::bSize, 285, r.available ? std::to_string(r.bytes) + " B" : "-");
            field(K::bCheck, 321, app::text(r.available ? K::bVerified : K::bNone));
            row(r.available ? K::bAvailable : K::bNone, 824, 211, r.available ? green : red);
            put(A::rule, 230, 357, 810, 7);
            if (nav.backupBusy) {
                row(backupCommit ? K::bCommit : K::bWork, 230, 409, red);
                drawText(std::to_string(backupKiB) + " KiB", 825, 409, 210, ink);
            } else if (nav.backupConfirm) {
                if (nav.backupAction) {
                    row(K::bWarn, 230, 378, red);
                    row(K::bWarn2, 230, 409, red);
                    drawText(std::string(app::text(K::bDelete)) + "  " + std::to_string(r.removed),
                             230, 446, 805, ink, 0.88f);
                } else
                    row(r.available ? K::bReplace : K::bFirst, 230, 405, red);
                row(K::bConfirm, 230, 498);
            } else {
                constexpr K messages[] = {
                    K::bReady,   K::bCreated, K::bRestored, K::bRecovered,    K::bCancel, K::bSpace,
                    K::bInvalid, K::bError,   K::bBlocked,  K::bIncompatible, K::bChanged};
                row(messages[static_cast<unsigned>(r.status)], 230, 396, red);
                K buttons[] = {K::bCreate, K::bRestore, K::bBack};
                for (int i = 0; i < 3; ++i) {
                    int x = 225 + i * 274;
                    if (nav.backupAction == i) put(A::selected, x, 466, 254, 52, -0.5);
                    drawText(app::text(buttons[i]), x + 22, 478, 220,
                             nav.backupAction == i ? paper
                                                   : (i == 1 && !r.available ? amber : ink));
                }
            }
            return;
        }
        put(A::panel, 284, 83, 712, 488, -1);
        put(A::tape, 265, 57);
        put(A::tape, 902, 492);
        K heading = (checking || preLaunch) ? K::waiting
                    : !nav.connected        ? K::reconnect
                    : nav.selected == 0     ? (canLaunch ? K::confirmTitle : K::noLaunch)
                                            : labels[nav.selected];
        label(heading, 366, 182, 554, ink, 45);
        put(A::rule, 366, 220, 539, 9);
        int y = 268;
        auto line = [&](K key, int color = ink) {
            label(key, 366, y, 548, color);
            y += 41;
        };
        if (preLaunch && statusData) {
            drawText(app::text(K::valPreLaunch), 366, 252, 548, ink, 0.95f);
            drawText(formatVerification(*statusData), 366, 294, 548, red, 0.95f);
            unsigned pct = statusData->progress.percent();
            SDL_Rect track{366, 344, 539, 22};
            SDL_SetRenderDrawColor(renderer, 33, 29, 25, 45);
            SDL_RenderFillRect(renderer, &track);
            SDL_SetRenderDrawColor(renderer, 33, 29, 25, 180);
            SDL_RenderDrawRect(renderer, &track);
            int fw = int((535u * pct) / 100u);
            if (fw > 0) {
                SDL_Rect fill{368, 346, fw, 18};
                SDL_SetRenderDrawColor(renderer, 157, 32, 29, 240);
                SDL_RenderFillRect(renderer, &fill);
            }
            drawText(app::text(K::valCancelHint), 366, 396, 548, ink, 0.9f);
        } else if (checking || !nav.connected) {
            put(A::frets, 534, 305);
        } else if (nav.selected == 7) {
            if (std::string_view(update::kLauncherVersion) == "1.0.0") {
                line(K::launcher, red);
            } else {
                drawText(std::string("GH3-NS Launcher  ") + update::kLauncherVersion, 366, y - 10,
                         548, red, 1.0f);
                y += 41;
            }
            line(K::creator);
            line(K::original);
            line(K::gameCredit);
            line(K::libraries);
            line(K::fonts);
            line(K::project, red);
        } else if (!canLaunch) {
            if (hasReport && status != K::notApp && status != K::noNext && status != K::failed) {
                drawText(app::text(stateKey(statusData->report.state)), 366, y, 548, red, 1.05f);
                y += 41;
                drawText(formatExec(statusData->report), 366, y, 548, ink, 0.9f);
                y += 38;
                drawText(formatGameData(statusData->report), 366, y, 548, ink, 0.9f);
                y += 41;
            } else {
                line(status, red);
            }
            line(K::unchanged);
        } else if (nav.selected == 1) {
            line(K::detected, red);
            line(K::hash);
            line(K::supported);
            line(K::directory);
            line(K::verified, red);
        } else {
            if (hasReport && !statusData->report.verifiedBuildId.empty()) {
                drawText("GH3-NS  " + statusData->report.verifiedBuildId, 366, y - 10, 548, red,
                         1.0f);
                y += 41;
            } else {
                line(K::detected, red);
            }
            line(unverified ? K::valVerifyFirst : K::confirmHint);
            put(A::button_a, 365, 385, 42, 42, 0, ink);
            label(K::confirm, 424, 406, 204, ink);
            put(A::button_b, 644, 385, 42, 42, 0, ink);
            label(K::back, 701, 406, 164, ink);
        }
    }
}
} // namespace ui
