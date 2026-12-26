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

    // Phase 4 Settings states: unsaved enabled motion + action bar focus
    nav.selected = 2;
    nav.detail = true;
    nav.settingsRow = 4;
    nav.settingsAction = 0;
    setData.draft.motionWhammy = true;
    setData.draft.motionStarPower = true;
    v.draw(nav, app::Key::ready, false, &readyData, &setData);
    SDL_RenderPresent(v.renderer);
    if (SDL_SaveBMP(surface, (std::string(argv[2]) + "/19_settings_pending.bmp").c_str()))
        return 3;

    // Coupled warning state
    nav.settingsRow = 0;
    setData.draft.motionStarPower = false;
    v.draw(nav, app::Key::ready, false, &readyData, &setData);
    SDL_RenderPresent(v.renderer);
    if (SDL_SaveBMP(surface, (std::string(argv[2]) + "/20_settings_coupled.bmp").c_str()))
        return 3;

    // Phase 4.2 Candidate A+B: independent motion + editable Multi5 language selector
    nav.settingsRow = 3;
    setData.independentMotion = true;
    setData.crossLanguageSaves = true;
    setData.draft.motionWhammy = true;
    setData.draft.motionStarPower = false;
    setData.draft.languageId = 5;
    v.draw(nav, app::Key::ready, false, &readyData, &setData);
    SDL_RenderPresent(v.renderer);
    if (SDL_SaveBMP(surface, (std::string(argv[2]) + "/21_settings_p42_lang_selector.bmp").c_str()))
        return 3;

    v.close();
    SDL_FreeSurface(surface);
}
