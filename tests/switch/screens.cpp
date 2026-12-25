// Visual fixtures only. Never inspect, write to or queue the game.
#include "ui/view.hpp"
#include <switch.h>
extern "C" const unsigned char ui_start[], ui_end[];

namespace {
ui::StatusViewData makeFixture(install::InstallState st) {
    ui::StatusViewData d;
    d.hasReport = true;
    auto &r = d.report;
    r.state = st;
    r.rootPath = "sdmc:/switch/gh3-nx";
    r.freeSpaceKnown = true;
    r.freeSpaceBytes = 64ull * 1024 * 1024 * 1024;
    if (st == install::InstallState::NotFound) return d;
    r.rootExists = true;
    if (st == install::InstallState::Incomplete) {
        r.nroExists = r.nroStructValid = true;
        r.nroSize = 65734710;
        r.xexExists = true;
        r.xexStructValid = r.xexSupported = true;
        r.gameDataDirExists = true;
        r.configExists = false;
        return d;
    }
    r.nroExists = r.configExists = r.xexExists = r.gameDataDirExists = true;
    r.nroSize = 65734710;
    r.xexSize = 10858496;
    r.dataDirsChecked = r.dataDirsPresent = 11;
    if (st == install::InstallState::Corrupted) {
        r.nroStructValid = false;
        r.nroError = install::NroError::SizeMismatch;
        r.xexStructValid = r.xexSupported = true;
        return d;
    }
    r.nroStructValid = true;
    if (st == install::InstallState::Unsupported) {
        r.xexStructValid = true;
        r.xexKnownUnsupported = true;
        r.xexSupported = false;
        return d;
    }
    r.xexStructValid = r.xexSupported = true;
    if (st == install::InstallState::UnknownBuild) {
        r.nroHashed = true;
        r.nroHashKnown = false;
        r.xexHashed = r.xexHashMatchesSupported = true;
        r.verificationScope = install::VerificationScope::CorePartial;
        r.dataCoreFilesChecked = r.dataCoreFilesMatched = 8;
        r.versionSource = install::VersionSource::NacpHintOnly;
        r.nroNacpVersion = "0.5.1-dev";
        return d;
    }
    if (st == install::InstallState::VerificationError) {
        r.hadIoError = true;
        r.nroError = install::NroError::ReadError;
        return d;
    }
    r.nroHashed = r.nroHashKnown = r.nroSizeMatchesManifest = true;
    r.xexHashed = r.xexHashMatchesSupported = true;
    r.verificationScope = install::VerificationScope::CorePartial;
    r.verifiedBuildId = "0.5.0-69d4437";
    r.versionSource = install::VersionSource::ManifestSha256;
    r.dataCoreFilesChecked = r.dataCoreFilesMatched = 8;
    r.customSongPackages = 7;
    r.mergedCatalogExists = r.mergedCatalogValid = true;
    r.savesFound = true;
    r.saveProfileCount = 1;
    r.saveFileCount = 3;
    r.achievementsFileExists = true;
    r.achievementsSize = 192;
    return d;
}
} // namespace

int main() {
    using S = install::InstallState;
    constexpr S states[] = {S::NotFound, S::Incomplete, S::Corrupted,
                            S::Unsupported, S::UnknownBuild, S::VerificationError};
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    ui::View v;
    if (!v.open() || !v.load(ui_start, uintptr_t(ui_end) - uintptr_t(ui_start)))
        return 1;
    ui::Navigation nav;
    nav.selected = 1;
    unsigned i = 0;
    padUpdate(&pad);
    while (appletMainLoop()) {
        SDL_PumpEvents();
        padUpdate(&pad);
        auto b = padGetButtonsDown(&pad);
        if (b & HidNpadButton_Plus)
            break;
        if (b & HidNpadButton_Down)
            i = (i + 1) % 7;
        nav.connected = i != 6;
        nav.detail = true;
        auto fx = makeFixture(states[i % 6]);
        v.draw(nav, app::Key::badNro, false, &fx);
        SDL_RenderPresent(v.renderer);
    }
}
