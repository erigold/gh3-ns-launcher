#include "ui/view.hpp"
#include <fstream>
#include <vector>

static ui::StatusViewData sampleReady() {
    ui::StatusViewData d;
    d.hasReport = true;
    auto &r = d.report;
    r.state = install::InstallState::Ready;
    r.rootPath = "sdmc:/switch/gh3-nx";
    r.rootExists = r.nroExists = r.configExists = r.xexExists = r.gameDataDirExists = true;
    r.nroStructValid = r.xexStructValid = r.xexSupported = true;
    r.nroSize = 65734710;
    r.xexSize = 10858496;
    r.nroHashed = r.nroHashKnown = r.nroSizeMatchesManifest = true;
    r.xexHashed = r.xexHashMatchesSupported = true;
    r.versionSource = install::VersionSource::ManifestSha256;
    r.verifiedBuildId = "0.5.0-69d4437";
    r.verificationScope = install::VerificationScope::CorePartial;
    r.dataDirsChecked = r.dataDirsPresent = 11;
    r.dataCoreFilesChecked = r.dataCoreFilesMatched = 8;
    r.customSongsDirExists = true;
    r.customSongPackages = 7;
    r.mergedCatalogExists = r.mergedCatalogValid = true;
    r.savesFound = true;
    r.saveProfileCount = 1;
    r.saveFileCount = 3;
    r.achievementsDirExists = r.achievementsFileExists = true;
    r.achievementsSize = 192;
    r.freeSpaceKnown = true;
    r.freeSpaceBytes = 148ull * 1024 * 1024 * 1024;
    return d;
}

static ui::SettingsViewData sampleSettings() {
    ui::SettingsViewData s;
    s.loaded = true;
    s.hasBackup = true;
    s.saved.motionWhammy = false;
    s.saved.motionStarPower = false;
    s.saved.languageId = 1;
    s.draft = s.saved;
    return s;
}

int main(int argc, char **argv) {
    if (argc != 3)
        return 1;
    std::ifstream file(argv[1], std::ios::binary);
    std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(file)), {});
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, 1280, 720, 32, SDL_PIXELFORMAT_RGBA32);
    if (!surface || bytes.size() < 9)
        return 4;
    for (auto length : {size_t(7), bytes.size() - 1}) {
        ui::View truncated;
        truncated.renderer = SDL_CreateSoftwareRenderer(surface);
        if (!truncated.renderer || truncated.load(bytes.data(), length))
            return 5;
        truncated.close();
        for (const auto &sprite : truncated.sprites)
            if (sprite.image)
                return 6;
    }
    ui::View v;
    v.renderer = SDL_CreateSoftwareRenderer(surface);
    if (!v.renderer || !v.load(bytes.data(), bytes.size()))
        return 2;
    ui::Navigation nav;
    nav.connected = true;
    auto readyData = sampleReady();
    auto setData = sampleSettings();
    for (int i = 0; i < 17; i++) {
        nav.selected = i % 8;
        nav.detail = i >= 8 && i < 16;
        nav.statusAction = 0;
        nav.settingsRow = 0;
        nav.settingsAction = 0;
        v.draw(nav, i == 16 ? app::Key::badNro : app::Key::ready, false,
               i == 16 ? nullptr : &readyData, &setData);
        SDL_RenderPresent(v.renderer);
        if (SDL_SaveBMP(surface, (std::string(argv[2]) + "/" + std::to_string(i) + ".bmp").c_str()))
            return 3;
    }

    // Phase 8.2.1 Settings states: Controller, Guitar Strumming, Guitar Tap + descriptions
    nav.selected = 2;
    nav.detail = true;
    nav.settingsRow = 0;
    nav.settingsAction = 0;
    setData.independentMotion = true;
    setData.crossLanguageSaves = true;
    setData.motionSensitivity = true;
    setData.guitarTap = true;
    setData.saved.controlMode = settings::ControlMode::Controller;
    setData.draft = setData.saved;
    v.draw(nav, app::Key::ready, false, &readyData, &setData);
    SDL_RenderPresent(v.renderer);
    if (SDL_SaveBMP(surface, (std::string(argv[2]) + "/19_settings_controller_default.bmp").c_str()))
        return 3;

    // Phase 8.2.1 Settings: Guitar Strumming + Independent Motion + Custom Sensitivities
    nav.settingsRow = 0;
    setData.draft.controlMode = settings::ControlMode::GuitarStrumming;
    setData.draft.motionWhammy = true;
    setData.draft.whammySensitivityPct = 150;
    setData.draft.motionStarPower = true;
    setData.draft.starPowerSensitivityPct = 60;
    v.draw(nav, app::Key::ready, false, &readyData, &setData);
    SDL_RenderPresent(v.renderer);
    if (SDL_SaveBMP(surface, (std::string(argv[2]) + "/20_settings_p821_guitar_strumming.bmp").c_str()))
        return 3;

    // Phase 8.2.1 Settings: Guitar Tap + Motion Whammy & Star Power + Sensitivities
    nav.settingsRow = 0;
    setData.draft.controlMode = settings::ControlMode::GuitarTap;
    setData.draft.motionWhammy = true;
    setData.draft.whammySensitivityPct = 140;
    setData.draft.motionStarPower = true;
    setData.draft.starPowerSensitivityPct = 120;
    v.draw(nav, app::Key::ready, false, &readyData, &setData);
    SDL_RenderPresent(v.renderer);
    if (SDL_SaveBMP(surface, (std::string(argv[2]) + "/21_settings_p821_guitar_tap.bmp").c_str()))
        return 3;

    // Phase 5 Custom Songs Manager previews (Library, Delete Confirm, Transfer Server)
    ui::SongsViewData songsData;
    songsData.loaded = true;
    auto addSampleSong = [&](const char *dir, const char *id, const char *title, const char *artist,
                             const char *year, uint64_t sz) {
        songs::SongEntry e;
        e.dirName = dir;
        e.songId = id;
        e.title = title;
        e.artist = artist;
        e.year = year;
        e.hasTitle = e.hasArtist = e.hasYear = e.hasMetadata = e.hasChart = e.hasAudio = true;
        e.sizeBytes = sz;
        e.fileCount = 9;
        songsData.library.totalSizeBytes += sz;
        songsData.library.songs.push_back(std::move(e));
    };
    addSampleSong("ch_americanidio_9418831b", "ch_americanidio_9418831b", "American Idiot", "Green Day", "2004", 9437184);
    addSampleSong("ch_givingintoth_7572b37b", "ch_givingintoth_7572b37b", "Giving In To The Love", "AURORA", "2022", 4393000);
    addSampleSong("ch_lacanciondeg_781365ff", "ch_lacanciondeg_781365ff", "La Cancion De Gary", "Bob Esponja", "2009", 2234000);
    addSampleSong("ch_rosapastel_2d6722b9", "ch_rosapastel_2d6722b9", "Rosa Pastel", "Belanova", "2006", 4624000);
    addSampleSong("custom_test_02", "dlc999002", "Second Synth Jam", "GH3 Custom Band", "2026", 1006000);
    addSampleSong("custom_test_01", "dlc999001", "Switch Test Riff", "GH3 Custom Synth", "2026", 1080000);
    addSampleSong("ch_wewillrockyo_138fedc9", "ch_wewillrockyo_138fedc9", "We Will Rock You", "Queen", "1977", 12163000);

    nav.selected = 3;
    nav.detail = true;
    nav.songsMode = ui::SongsSubmode::library;
    nav.songIndex = 0;
    nav.songsAction = 0;
    v.draw(nav, app::Key::ready, false, &readyData, &setData, &songsData);
    SDL_RenderPresent(v.renderer);
    if (SDL_SaveBMP(surface, (std::string(argv[2]) + "/22_songs_library.bmp").c_str()))
        return 3;

    nav.songsMode = ui::SongsSubmode::deleteConfirm;
    nav.deleteConfirmBtn = 0;
    v.draw(nav, app::Key::ready, false, &readyData, &setData, &songsData);
    SDL_RenderPresent(v.renderer);
    if (SDL_SaveBMP(surface, (std::string(argv[2]) + "/23_songs_delete_confirm.bmp").c_str()))
        return 3;

    nav.songsMode = ui::SongsSubmode::transfer;
    songsData.transfer.running = true;
    songsData.transfer.phase = songs::TransferPhase::Receiving;
    songsData.transfer.ipAddress = "192.168.1.43";
    songsData.transfer.port = 8080;
    songsData.transfer.sessionCode = "482913";
    songsData.transfer.bytesReceived = 640000;
    songsData.transfer.bytesTotal = 1600000;
    songsData.transfer.installedCount = 1;
    songsData.transfer.lastTitle = "Synthetic Riff";
    songsData.transfer.lastArtist = "Synth Unit";
    v.draw(nav, app::Key::ready, false, &readyData, &setData, &songsData);
    SDL_RenderPresent(v.renderer);
    if (SDL_SaveBMP(surface, (std::string(argv[2]) + "/24_songs_transfer.bmp").c_str()))
        return 3;

    // Phase 6 Updates Manager previews (Update Available, Downloading, Restart Ready)
    ui::UpdatesViewData updData;
    updData.hasCheck = true;
    updData.report.checked = true;
    updData.report.gh3.installedVersion = "0.5.0-69d4437";
    updData.report.gh3.latestVersion = "0.5.0-69d4437";
    updData.report.gh3.status = update::UpdateStatus::UpToDate;
    updData.report.gh3.releaseNotes = "Joy-Con motion opt-in and stock Switch defaults (2026.12.21.1)";
    updData.report.gh3.installerUrl = update::kOfficialInstallerUrl;
    updData.report.gh3.requiresInstaller = true;
    updData.report.launcher.installedVersion = "0.4.0";
    updData.report.launcher.latestVersion = "0.5.0";
    updData.report.launcher.status = update::UpdateStatus::UpdateAvailable;
    updData.report.launcher.directInstallSupported = true;
    updData.report.launcher.releaseNotes = "Phase 6 Update Manager with HTTPS self-update.";
    updData.report.launcher.statusDetail = "Ready to download & install";

    nav.selected = 4;
    nav.detail = true;
    nav.updatesAction = 1;
    v.draw(nav, app::Key::ready, false, &readyData, &setData, &songsData, &updData);
    SDL_RenderPresent(v.renderer);
    if (SDL_SaveBMP(surface, (std::string(argv[2]) + "/25_updates_available.bmp").c_str()))
        return 3;

    updData.busy = true;
    updData.installing = true;
    updData.progress = {update::InstallPhase::Downloading, 4657180, 9314360};
    nav.updatesAction = 0;
    v.draw(nav, app::Key::ready, false, &readyData, &setData, &songsData, &updData);
    SDL_RenderPresent(v.renderer);
    if (SDL_SaveBMP(surface, (std::string(argv[2]) + "/26_updates_downloading.bmp").c_str()))
        return 3;

    updData.busy = false;
    updData.installing = false;
    updData.restartReady = true;
    nav.updatesAction = 1;
    v.draw(nav, app::Key::ready, false, &readyData, &setData, &songsData, &updData);
    SDL_RenderPresent(v.renderer);
    if (SDL_SaveBMP(surface, (std::string(argv[2]) + "/27_updates_restart.bmp").c_str()))
        return 3;

    // Phase 7 Achievements Viewer preview
    ui::AchievementsViewData achData;
    achData.loaded = true;
    achData.report.state = achievements::AchievementsState::Ready;
    achData.report.metadataPresent = achData.report.metadataValid = true;
    achData.report.progressFilePresent = achData.report.progressValid = true;
    achData.report.totalCount = 59;
    achData.report.unlockedCount = 3;
    achData.report.lockedCount = 56;
    achData.report.progressPercent = 5;
    achData.report.earnedGamerscore = 25;
    achData.report.totalGamerscore = 1000;
    auto pushAch = [&](uint32_t id, uint32_t gs, uint32_t fl, bool unl, const char *dt,
                       const char *lbl, const char *desc, const char *lck) {
        achievements::AchievementItem a;
        a.id = id;
        a.gamerscore = gs;
        a.flags = fl;
        a.hasFlags = true;
        a.isSecret = (fl & 0x08u) == 0u;
        a.unlocked = unl;
        a.unlockedDate = dt;
        a.label = lbl;
        a.description = desc;
        a.lockedDescription = lck;
        achData.report.items.push_back(std::move(a));
    };
    pushAch(46, 10, 9, true, "2026-12-08", "Perfectionist", "100% a song", "100% a song");
    pushAch(36, 10, 9, true, "2026-12-08", "Silver Streaker",
            "Earn a 250 note streak in Career or Quick Play", "");
    pushAch(35, 5, 9, true, "2026-01-05", "Bronze Streaker",
            "Earn a 100 note Streak in Career or Quick Play", "");
    pushAch(6, 30, 9, false, "", "Enlightened Guitarist", "Gold Stars 20 songs on Expert",
            "Gold Star 20 songs on Expert");
    pushAch(53, 5, 1, false, "", "Blowin' It", "Fail any song 10 times", "");
    achData.filteredIndices = {0, 1, 2, 3, 4};

    nav.selected = 5;
    nav.detail = true;
    nav.achFilter = 0;
    nav.achIndex = 0;
    v.draw(nav, app::Key::ready, false, &readyData, &setData, &songsData, &updData, &achData);
    SDL_RenderPresent(v.renderer);
    if (SDL_SaveBMP(surface, (std::string(argv[2]) + "/28_achievements_viewer.bmp").c_str()))
        return 3;

    nav.achIndex = 4; // Secret achievement selected while locked!
    v.draw(nav, app::Key::ready, false, &readyData, &setData, &songsData, &updData, &achData);
    SDL_RenderPresent(v.renderer);
    if (SDL_SaveBMP(surface, (std::string(argv[2]) + "/29_achievements_secret_locked.bmp").c_str()))
        return 3;

    v.close();
    SDL_FreeSurface(surface);
}
