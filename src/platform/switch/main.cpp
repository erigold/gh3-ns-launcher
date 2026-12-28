#include "achievements/manager.hpp"
#include "backup/worker.hpp"
#include "app/core.hpp"
#include "install/manager.hpp"
#include "install/worker.hpp"
#include "settings/manager.hpp"
#include "songs/manager.hpp"
#include "songs/transfer_server.hpp"
#include "update/http_client.hpp"
#include "update/manager.hpp"
#include "update/worker.hpp"
#include "ui/view.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <malloc.h>
#include <switch.h>
#ifdef MEASURE
#include <netinet/in.h>
#endif

extern "C" const unsigned char ui_start[], ui_end[];

namespace {
using namespace app;

Key mapStateToCoreKey(const install::InstallationReport &r) {
    using S = install::InstallState;
    switch (r.state) {
    case S::Ready:
        if (r.verificationScope == install::VerificationScope::CorePartial &&
            r.nroHashed && r.xexHashed && r.nroHashKnown && r.xexHashMatchesSupported &&
            !r.wasCancelled && install::isSafeExecutablePath(r.executablePath)) {
            return Key::ready;
        }
        return Key::invalid;
    case S::NotFound:
        return Key::missing;
    case S::Incomplete:
        return !r.nroExists ? Key::missing : Key::data;
    case S::Unsupported:
        return Key::data;
    case S::Corrupted:
        return !r.nroStructValid ? Key::invalid : Key::data;
    case S::UnknownBuild:
        return Key::invalid;
    case S::VerificationError:
        return Key::invalid;
    case S::Unverified:
        return Key::checking;
    }
    return Key::invalid;
}

Key mapSettingsErrorKey(settings::SettingsError err) {
    using E = settings::SettingsError;
    switch (err) {
    case E::NotFound: return Key::setErrNotFound;
    case E::InvalidToml: return Key::setErrInvalidToml;
    case E::IncompatibleCombination: return Key::setCoupledNote;
    case E::UnsupportedFeature: return Key::setStrumNotice;
    case E::ConflictingProviders: return Key::setErrConflict;
    case E::ExternalModification: return Key::setErrExternal;
    case E::InsufficientSpace: return Key::setErrSpace;
    case E::BackupFailed: return Key::setErrBackup;
    case E::ReplaceFailedRolledBack: return Key::setErrRollback;
    case E::NoValidBackup:
    case E::CorruptedBackup: return Key::setErrNoBackup;
    case E::AmbiguousRecovery: return Key::setErrRecovery;
    default: return Key::setErrWrite;
    }
}

struct Switch final : Services {
    ui::View view;
    backup::Worker backups;
    std::string backupRoot() const {
        if (userRootOverride.empty())
            return nroOverride.empty() ? statusData.report.rootPath : std::string{};
        auto root = userRootOverride.substr(0, userRootOverride.rfind('/'));
        if (userRootOverride != root + "/gh3" ||
            (nroOverride != root + "/gh3.nro" && nroOverride != root + "/gh3-nx.nro"))
            return {};
        return root;
    }
    install::PosixReadOnlyFs fs;
    install::Manager manager{fs};
    install::VerificationWorker worker;
    settings::PosixSettingsFs settingsFs;
    settings::SettingsManager settingsMgr{settingsFs};
    songs::PosixSongFs songFs;
    songs::SongManager songMgr{songFs};
    songs::TransferServer transferServer{songMgr};
    update::CurlHttpClient httpClient{};
    update::PosixUpdateFs updateFs;
    update::UpdateManager updateMgr{httpClient, updateFs};
    update::UpdateWorker updateWorker;
    achievements::AchievementsManager achMgr{fs};
    ui::StatusViewData statusData{};
    ui::SettingsViewData settingsData{};
    ui::SongsViewData songsData{};
    ui::UpdatesViewData updatesData{};
    ui::AchievementsViewData achData{};
    std::string settingsBaselineSha;
    std::string userRootOverride;
    std::string nroOverride;
    std::string selfNroPath;
    std::string cliRestartArgs;
    install::DiscoveryConfig discoveryCfg{};

    static std::string normalizeSwitchPath(const std::string &p) {
        if (p.compare(0, 6, "sdmc:/") == 0) return p;
        if (!p.empty() && p.front() == '/') return "sdmc:" + p;
        return p;
    }

    void configureOverrides(const std::string &userRoot, const std::string &nroPath,
                            const std::string &selfPath, const std::string &updateManifestUrl,
                            const std::string &gh3ManifestUrl, const std::string &caCertPath,
                            const std::string &restartArgs) {
        if (!userRoot.empty() && install::isValidRootPath(userRoot)) {
            userRootOverride = install::normalizeRootPath(userRoot);
            songMgr.setUserRoot(userRootOverride);
            achMgr.setUserRoot(userRootOverride);
        }
        if (!nroPath.empty() && install::isSafeExecutablePath(nroPath)) {
            nroOverride = nroPath;
            discoveryCfg.nroOverride = nroPath;
        }
        std::string normSelf = normalizeSwitchPath(selfPath);
        if (!normSelf.empty() && install::isSafeExecutablePath(normSelf)) {
            selfNroPath = normSelf;
        }
        cliRestartArgs = restartArgs;
        if (!caCertPath.empty()) {
            httpClient.setCaBundlePath(normalizeSwitchPath(caCertPath));
        }
        update::UpdateConfig ucfg = updateMgr.config();
        ucfg.selfNroPath = selfNroPath;
        ucfg.installedLauncherVersion = update::kLauncherVersion;
        if (!updateManifestUrl.empty()) ucfg.launcherManifestUrl = updateManifestUrl;
        if (!gh3ManifestUrl.empty()) ucfg.gh3ManifestUrl = gh3ManifestUrl;
        u32 hos = hosversionGet();
        if (hos) {
            char hbuf[32];
            std::snprintf(hbuf, sizeof hbuf, "%u.%u.%u",
                          static_cast<unsigned>(HOSVER_MAJOR(hos)),
                          static_cast<unsigned>(HOSVER_MINOR(hos)),
                          static_cast<unsigned>(HOSVER_MICRO(hos)));
            ucfg.runningHosVersion = hbuf;
        }
        updateMgr.setConfig(ucfg);
        updatesData.installedLauncherVersion = update::kLauncherVersion;
    }

    bool close() {
        backups.join();
        updateWorker.stopAndJoin();
        transferServer.stop();
        worker.stopAndJoin();
        view.close();
        for (auto &s : view.sprites)
            if (s.image)
                return false;
        return !view.window && !view.renderer && !SDL_WasInit(0);
    }

    bool restartSelf() {
        if (selfNroPath.empty() || !install::isSafeExecutablePath(selfNroPath) || !nextLoad()) {
            return false;
        }
        if (!close()) return false;
        std::string argLine = selfNroPath;
        if (!cliRestartArgs.empty()) {
            argLine += " ";
            argLine += cliRestartArgs;
        }
        return R_SUCCEEDED(envSetNextLoad(selfNroPath.c_str(), argLine.c_str()));
    }

    bool application() const override { return appletGetAppletType() == AppletType_Application; }
    bool nextLoad() const override { return envHasNextLoad(); }

    Key inspect() override {
        if (!statusData.hasReport) {
            statusData.report = manager.discover(discoveryCfg);
            statusData.hasReport = true;
        }
        return mapStateToCoreKey(statusData.report);
    }

    uint32_t queue(const char *path, const char *argv) override {
        if (backups.job.pending()) return 1;
        std::string targetPath = nroOverride.empty() ? std::string(path) : nroOverride;
        if (!install::isSafeExecutablePath(targetPath)) {
            return 1;
        }
        if (nroOverride.empty() && std::strcmp(path, target) != 0) {
            return 1;
        }
        if (!close())
            return 1;
        if (!userRootOverride.empty()) {
            char args[1024];
            const char *sdUser = userRootOverride.compare(0, 5, "sdmc:") == 0
                                     ? userRootOverride.c_str() + 5
                                     : userRootOverride.c_str();
            std::string cacheBase = backupRoot();
            if (cacheBase.empty()) cacheBase = userRootOverride;
            const char *sdCache = cacheBase.compare(0, 5, "sdmc:") == 0
                                      ? cacheBase.c_str() + 5
                                      : cacheBase.c_str();
            int n = snprintf(args, sizeof args,
                             "%s --game_data_root=/switch/gh3-nx/game --user_data_root=%s"
                             " --cache_root=%s/cache --gh3_switch_gpu_boost=false"
                             " --switch_gpu_mhz=0 --input_xbox_layout=false"
                             " --log_file=%s/nextload-gh3.log",
                             targetPath.c_str(), sdUser, sdCache, userRootOverride.c_str());
            if (n < 0 || n >= int(sizeof args)) return 1;
            return envSetNextLoad(targetPath.c_str(), args);
        }
#ifdef MEASURE
        // Private test build only. Use the nxlink sender and fresh output paths.
        const auto *ip = reinterpret_cast<const unsigned char *>(&__nxlink_host);
        if (!__nxlink_host.s_addr)
            return 1;
        char args[1024];
        auto id = static_cast<unsigned long long>(armGetSystemTick());
        int n = snprintf(
            args, sizeof args,
            "%s --gh3_audio_probe_host=%u.%u.%u.%u --gh3_audio_probe_port=28775"
            " --gh3_thermal_probe_port=28776 --gh3_switch_gpu_boost=false --switch_gpu_mhz=0"
            " --input_xbox_layout=false"
            " --gh3_swap_capture_path=sdmc:/switch/p4-%llu.bin --log_file=sdmc:/switch/p4-%llu.log",
            argv, ip[0], ip[1], ip[2], ip[3], id, id);
        if (n < 0 || n >= int(sizeof args))
            return 1;
        return envSetNextLoad(path, args);
#else
        return envSetNextLoad(path, argv);
#endif
    }
};

u64 now() { return armTicksToNs(armGetSystemTick()) / 1000; }
u64 threadTicks() {
    u64 ticks = 0;
    return R_SUCCEEDED(svcGetInfo(&ticks, InfoType_ThreadTickCount, envGetMainThreadHandle(),
                                  TickCountInfo_Total))
               ? ticks
               : 0;
}
double rate(PcvModuleId id) {
    ClkrstSession session{};
    u32 hz = 0;
    if (R_SUCCEEDED(clkrstOpenSession(&session, id, 3))) {
        clkrstGetClockRate(&session, &hz);
        clkrstCloseSession(&session);
    }
    return hz / 1e6;
}

struct Metrics {
    std::array<u64, 3600> times{};
    std::array<u64, 1800> verifyTimes{};
    unsigned frames = 0, verifyFrames = 0, moves = 0;
    u64 last = 0, total = 0, verifyTotal = 0, response = 0;
    u64 init = 0, load = 0, ready = 0, idleStart = 0, ticks = 0;
    u64 discoveryUs = 0, verifyUs = 0, cancelUs = 0;
    u64 settingsLoadUs = 0, settingsApplyUs = 0, settingsRestoreUs = 0;
    u64 songScanUs = 0, songDeleteUs = 0, songTransferMs = 0;
    u64 updateCheckMs = 0, updateDownloadMs = 0, updateInstallMs = 0;
    u64 achScanUs = 0;
    u64 backupScanUs = 0, backupCreateUs = 0, backupVerifyUs = 0, backupRestoreUs = 0;
    double cpu = -1;

    void frame(u64 end, bool idle, u64 moved, bool duringVerify) {
        if (moved) {
            response += end - moved;
            ++moves;
        }
        if (last) {
            u64 dt = end - last;
            if (frames < times.size()) {
                times[frames++] = dt;
                total += dt;
            }
            if (duringVerify && verifyFrames < verifyTimes.size()) {
                verifyTimes[verifyFrames++] = dt;
                verifyTotal += dt;
            }
        }
        last = end;
        if (!idle || duringVerify)
            idleStart = 0;
        else if (cpu < 0) {
            if (!idleStart) {
                idleStart = end;
                ticks = threadTicks();
            } else if (end - idleStart >= 3000000) {
                auto current = threadTicks();
                if (ticks && current >= ticks)
                    cpu = armTicksToNs(current - ticks) / 10.0 / (end - idleStart);
                idleStart = 0;
            }
        }
    }

    void display(PadState &pad, Switch &platform, bool error) {
        u64 mem = 0;
        svcGetInfo(&mem, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
        auto heap = mallinfo().uordblks;
        double cpuMHz = 0, gpuMHz = 0, ramMHz = 0;
        if (R_SUCCEEDED(clkrstInitialize())) {
            cpuMHz = rate(PcvModuleId_CpuBus);
            gpuMHz = rate(PcvModuleId_GPU);
            ramMHz = rate(PcvModuleId_EMC);
            clkrstExit();
        }
        bool clean = platform.close();
        if (!consoleInit(nullptr))
            return;
        printf("\n  %s\n\n", text(error ? Key::videoError : Key::statsTitle));
        if (frames && total) {
            std::sort(times.begin(), times.begin() + frames);
            printf("  %s   %u / %.3f\n", text(Key::frames), frames, frames * 1e6 / total);
            printf("  %s   %.3f / %.3f / %.3f\n", text(Key::times), total / 1e3 / frames,
                   times[(frames * 95 - 1) / 100] / 1e3, times[(frames * 99 - 1) / 100] / 1e3);
        }
        if (verifyFrames && verifyTotal) {
            std::sort(verifyTimes.begin(), verifyTimes.begin() + verifyFrames);
            printf("  %s   %.3f / %.3f / %.3f\n", text(Key::statVerifyFps),
                   verifyFrames * 1e6 / verifyTotal,
                   verifyTimes[(verifyFrames * 95 - 1) / 100] / 1e3,
                   verifyTimes[(verifyFrames * 99 - 1) / 100] / 1e3);
        }
        printf("  %s   %.1f / %.1f / %.1f\n", text(Key::statDiscovery),
               discoveryUs / 1e3, verifyUs / 1e3, cancelUs / 1e3);
        printf("  %s   %.2f / %.2f / %.2f\n", text(Key::statSettingsIo),
               settingsLoadUs / 1e3, settingsApplyUs / 1e3, settingsRestoreUs / 1e3);
        printf("  %s   %.2f / %.2f / %llu\n", text(Key::statSongsIo),
               songScanUs / 1e3, songDeleteUs / 1e3,
               static_cast<unsigned long long>(songTransferMs));
        printf("  %s   %llu / %llu / %llu\n", text(Key::statUpdatesIo),
               static_cast<unsigned long long>(updateCheckMs),
               static_cast<unsigned long long>(updateDownloadMs),
               static_cast<unsigned long long>(updateInstallMs));
        printf("  %s  %.2f / %.2f / %.2f / %.2f\n", text(Key::statBackup), backupScanUs / 1e3,
               backupCreateUs / 1e3, backupVerifyUs / 1e3, backupRestoreUs / 1e3);
        printf("  %s   %.2f\n", text(Key::statAchIo), achScanUs / 1e3);
        printf("  %s   %.1f / %.1f / %.1f\n", text(Key::startup), init / 1e3, load / 1e3,
               ready / 1e3);
        printf("  %s   %.2f / %.2f\n", text(Key::memory), heap / 1048576., mem / 1048576.);
        printf("  %s   %u / %.3f\n", text(Key::response), moves,
               moves ? response / 1e3 / moves : 0.);
        printf("  %s   %.2f\n", text(Key::cpu), cpu);
        printf("  %s   %.1f / %.1f / %.1f\n", text(Key::clocks), cpuMHz, gpuMHz, ramMHz);
        printf("  %s   %s\n\n  %s\n", text(Key::cleanup), text(clean ? Key::yes : Key::no),
               text(Key::finish));
        consoleUpdate(nullptr);
        while (appletMainLoop()) {
            padUpdate(&pad);
            if (padGetButtonsDown(&pad) & HidNpadButton_Plus)
                break;
            svcSleepThread(16666667);
        }
        consoleExit(nullptr);
    }
};

Key statusOf(const Core &core) {
    switch (core.event(core.count() - 1)) {
    case Key::ready:
        return Key::ready;
    case Key::checking:
        return Key::checking;
    case Key::blocked:
        return Key::notApp;
    case Key::unavailable:
        return Key::noNext;
    case Key::missing:
        return Key::missingFile;
    case Key::invalid:
        return Key::badNro;
    case Key::data:
        return Key::badData;
    default:
        return Key::failed;
    }
}
} // namespace

int main(int argc, char **argv) {
    const auto start = now();
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    Switch platform;
    std::string cliUserRoot, cliNro, cliSelfNro, cliUpdManifest, cliGh3Manifest, cliCaCert;
    std::string cliRestartArgs;
    if (argc > 0 && argv[0]) cliSelfNro = argv[0];
    for (int i = 1; i < argc; ++i) {
        if (!argv[i]) continue;
        if (std::strncmp(argv[i], "--user-root=", 12) == 0) {
            cliUserRoot = argv[i] + 12;
        } else if (std::strncmp(argv[i], "--nro=", 6) == 0) {
            cliNro = argv[i] + 6;
        } else if (std::strncmp(argv[i], "--self-nro=", 11) == 0) {
            cliSelfNro = argv[i] + 11;
        } else if (std::strncmp(argv[i], "--update-manifest=", 18) == 0) {
            cliUpdManifest = argv[i] + 18;
        } else if (std::strncmp(argv[i], "--gh3-manifest=", 15) == 0) {
            cliGh3Manifest = argv[i] + 15;
        } else if (std::strncmp(argv[i], "--ca-cert=", 10) == 0) {
            cliCaCert = argv[i] + 10;
        } else {
            continue;
        }
        if (!cliRestartArgs.empty()) cliRestartArgs += " ";
        cliRestartArgs += argv[i];
    }
    platform.configureOverrides(cliUserRoot, cliNro, cliSelfNro, cliUpdManifest, cliGh3Manifest,
                                cliCaCert, cliRestartArgs);
    Core core(platform);
    static Metrics metrics;
    ui::Navigation nav;
    auto &v = platform.view;
    if (!v.open()) {
        metrics.display(pad, platform, true);
        return 1;
    }
    metrics.init = now() - start;
    if (!v.load(ui_start, uintptr_t(ui_end) - uintptr_t(ui_start))) {
        metrics.display(pad, platform, true);
        return 1;
    }
    metrics.load = now() - start - metrics.init;

    auto present = [&](bool checking) {
        v.draw(nav, statusOf(core), checking, &platform.statusData, &platform.settingsData,
               &platform.songsData, &platform.updatesData, &platform.achData);
        SDL_RenderPresent(v.renderer);
    };

    // Fast startup discovery + recovery check for any interrupted settings/update transaction.
    present(true);
    {
        u64 t0 = now();
        if (!platform.userRootOverride.empty() && !platform.backupRoot().empty()) {
            settings::SettingsConfig cfg;
            cfg.installRoot = platform.backupRoot();
            cfg.configPath = cfg.installRoot + "/gh3.toml";
            platform.backups.job.root = cfg.installRoot;
            cfg.backupDir =
                std::string(settings::kDefaultBackupDir) + "/settings-" +
                platform.backups.job.directory().substr(platform.backups.job.store.size() + 1);
            platform.settingsMgr.setConfig(cfg);
        }
        platform.backups.job.root = platform.userRootOverride.empty()
                                        ? platform.discoveryCfg.defaultRoot
                                        : platform.backupRoot();
        if (!platform.backups.job.root.empty() && !platform.backups.job.pending())
            platform.settingsMgr.recoverIfNeeded();
        if (!platform.selfNroPath.empty()) {
            platform.updateMgr.recoverIfNeeded(platform.selfNroPath);
        }
        platform.statusData.report = platform.manager.discover(platform.discoveryCfg);
        platform.statusData.hasReport = true;
        metrics.discoveryUs = now() - t0;
    }
    core.handle(Action::refresh);

    auto &bw = platform.backups;
    auto startBackup = [&](backup::Action op) {
        const auto &rep = platform.statusData.report;
        const auto root = platform.backupRoot();
        if (!root.empty()) bw.job.root = root;
        auto &data = v.backupData;
        v.backupCommit = false;
        v.backupKiB = 0;
        if (op == backup::Action::Inspect) data = {};
        data.root = bw.job.root;
        if (root.empty() ||
            (!bw.job.pending() &&
             (!rep.xexSupported || !rep.nroStructValid ||
              (platform.userRootOverride.empty() &&
               (rep.userRootPath != rep.rootPath + "/gh3" || rep.pathEscapeDetected))))) {
            data.status = backup::Status::Incompatible;
            data.token.clear();
            return;
        }
        bw.job.executable =
            platform.userRootOverride.empty() ? rep.executablePath : platform.nroOverride;
        bw.job.settingsJournal = platform.settingsMgr.config().backupDir + "/journal.txt";
        bw.job.version.clear();
        nav.backupBusy = bw.start(op, data);
        if (!nav.backupBusy) data.status = backup::Status::Error;
    };
    bw.job.root = platform.backupRoot();
    if (bw.job.root.empty()) bw.job.root = platform.discoveryCfg.defaultRoot;
    if (bw.job.pending()) {
        nav.selected = 6;
        nav.detail = true;
        startBackup(backup::Action::Inspect);
    }

    u64 workerStartUs = 0;
    u64 cancelStartUs = 0;
    bool preLaunchPending = false;
    bool workerDiscoverOnly = false;
    unsigned lastTransferInstalledCount = 0;

    auto refreshSongsLibrary = [&](bool keepMessage) {
        if (platform.userRootOverride.empty() && platform.statusData.hasReport &&
            !platform.statusData.report.userRootPath.empty()) {
            platform.songMgr.setUserRoot(platform.statusData.report.userRootPath);
        }
        u64 t0 = now();
        platform.songsData.library = platform.songMgr.listSongs();
        metrics.songScanUs = now() - t0;
        platform.songsData.loaded = true;
        if (platform.songsData.library.songs.empty()) {
            nav.songIndex = 0;
        } else if (nav.songIndex >= int(platform.songsData.library.songs.size())) {
            nav.songIndex = int(platform.songsData.library.songs.size()) - 1;
        }
        if (!keepMessage) {
            platform.songsData.hasMessage = false;
            platform.songsData.messageIsError = false;
            platform.songsData.messageIsOk = false;
            platform.songsData.messageText.clear();
        }
        if (platform.statusData.hasReport) {
            platform.statusData.report.customSongPackages =
                static_cast<unsigned>(platform.songsData.library.songs.size());
        }
    };

    auto rebuildAchFilter = [&]() {
        auto mode = static_cast<achievements::FilterMode>(std::clamp(nav.achFilter, 0, 2));
        platform.achData.filteredIndices =
            achievements::AchievementsManager::filterIndices(platform.achData.report, mode);
        if (platform.achData.filteredIndices.empty()) {
            nav.achIndex = 0;
        } else if (nav.achIndex >= int(platform.achData.filteredIndices.size())) {
            nav.achIndex = int(platform.achData.filteredIndices.size()) - 1;
        }
    };

    auto loadAchievementsState = [&]() {
        if (platform.userRootOverride.empty() && platform.statusData.hasReport &&
            !platform.statusData.report.userRootPath.empty()) {
            platform.achMgr.setUserRoot(platform.statusData.report.userRootPath);
        }
        u64 t0 = now();
        platform.achData.report = platform.achMgr.load();
        metrics.achScanUs = now() - t0;
        platform.achData.loaded = true;
        rebuildAchFilter();
    };

    auto loadSettingsState = [&]() {
        const auto caps = platform.statusData.hasReport && platform.statusData.report.nroHashed
                              ? install::capabilitiesForVerifiedSha256(
                                    install::kDefaultManifest, platform.statusData.report.nroSha256)
                              : install::BuildCapabilities{};
        platform.settingsMgr.setCapabilities(caps);
        u64 t0 = now();
        auto res = platform.settingsMgr.load();
        metrics.settingsLoadUs = now() - t0;
        auto &sd = platform.settingsData;
        sd.loaded = true;
        sd.hasBackup = res.hasValidBackup;
        sd.independentMotion = caps.independentMotion;
        sd.crossLanguageSaves = caps.crossLanguageSaves;
        sd.motionSensitivity = caps.motionSensitivity;
        sd.guitarTap = caps.guitarTap;
        if (res.error != settings::SettingsError::Ok) {
            sd.loadFailed = true;
            sd.hasMessage = true;
            sd.messageIsError = true;
            sd.messageIsOk = false;
            sd.messageKey = mapSettingsErrorKey(res.error);
            platform.settingsBaselineSha.clear();
            return;
        }
        sd.loadFailed = false;
        sd.saved = res.current;
        sd.draft = res.current;
        platform.settingsBaselineSha = res.baselineSha256;
        if (res.recovery.recovered) {
            sd.hasMessage = true;
            sd.messageIsError = false;
            sd.messageIsOk = true;
            sd.messageKey = Key::setRecoveredOk;
        } else if (res.hadConflictingProviders) {
            sd.hasMessage = true;
            sd.messageIsError = true;
            sd.messageIsOk = false;
            sd.messageKey = Key::setErrConflict;
        } else if (res.hadClampedSensitivity) {
            sd.hasMessage = true;
            sd.messageIsError = false;
            sd.messageIsOk = false;
            sd.messageKey = Key::setSensClampedNote;
        } else {
            sd.hasMessage = false;
            sd.messageIsError = false;
            sd.messageIsOk = false;
        }
    };

    auto startVerification = [&](bool forLaunch) {
        if (platform.worker.running()) {
            if (forLaunch && !workerDiscoverOnly) preLaunchPending = true;
            return;
        }
        workerStartUs = now();
        cancelStartUs = 0;
        workerDiscoverOnly = false;
        if (platform.worker.start(platform.manager, platform.discoveryCfg)) {
            platform.statusData.verifying = true;
            platform.statusData.preLaunchVerifying = forLaunch;
            preLaunchPending = forLaunch;
            platform.statusData.progress = platform.worker.progress();
        }
    };

    auto startAsyncRefresh = [&]() {
        if (platform.worker.running()) {
            platform.worker.stopAndJoin();
            platform.statusData.verifying = false;
            preLaunchPending = false;
            platform.statusData.preLaunchVerifying = false;
        }
        workerStartUs = now();
        cancelStartUs = 0;
        workerDiscoverOnly = true;
        if (platform.worker.startDiscover(platform.manager, platform.discoveryCfg)) {
            platform.statusData.verifying = true;
            platform.statusData.progress = platform.worker.progress();
        }
    };

    auto cancelVerification = [&]() {
        if (platform.worker.running() && !cancelStartUs) {
            cancelStartUs = now();
            platform.worker.requestCancel();
        }
        preLaunchPending = false;
        platform.statusData.preLaunchVerifying = false;
    };

    while (appletMainLoop()) {
        SDL_Event event;
        while (SDL_PollEvent(&event))
            if (event.type == SDL_QUIT)
                return platform.close() ? 0 : 1;

        if (nav.backupBusy) {
            v.backupKiB = bw.job.processed / 1024;
            v.backupCommit = bw.job.committing;
            if (bw.poll(v.backupData)) {
                nav.backupBusy = false;
                const auto &data = v.backupData;
                metrics.backupScanUs = data.scanUs;
                metrics.backupVerifyUs = data.verifyUs;
                if (data.status == backup::Status::Created) metrics.backupCreateUs = data.totalUs;
                if (data.status == backup::Status::Restored) metrics.backupRestoreUs = data.totalUs;
            }
        }
        // Poll background worker (non-blocking for both Verify and async Refresh)
        if (platform.statusData.verifying) {
            platform.statusData.progress = platform.worker.progress();
            if (platform.worker.hasFinished()) {
                install::InstallationReport result;
                if (platform.worker.takeResult(result)) {
                    u64 doneUs = now();
                    if (workerDiscoverOnly) {
                        metrics.discoveryUs = doneUs - workerStartUs;
                    } else if (result.wasCancelled) {
                        if (cancelStartUs) metrics.cancelUs = doneUs - cancelStartUs;
                        result.wasCancelled = true;
                    } else if (workerStartUs) {
                        metrics.verifyUs = doneUs - workerStartUs;
                    }
                    platform.statusData.report = std::move(result);
                    platform.statusData.hasReport = true;
                }
                platform.statusData.verifying = false;
                bool launchNow = !workerDiscoverOnly && preLaunchPending &&
                                 platform.statusData.report.state == install::InstallState::Ready;
                preLaunchPending = false;
                workerDiscoverOnly = false;
                platform.statusData.preLaunchVerifying = false;
                cancelStartUs = 0;
                if (launchNow) {
                    core.handle(Action::launch);
                    if (core.finished())
                        return 0;
                    if (!v.renderer) {
                        if (consoleInit(nullptr)) {
                            printf("\n  %s\n", text(Key::failed));
                            consoleUpdate(nullptr);
                            svcSleepThread(2000000000LL);
                            consoleExit(nullptr);
                        }
                        return 1;
                    }
                } else {
                    core.handle(Action::refresh);
                }
            }
        }

        // Poll wireless transfer server status while active
        if (platform.transferServer.isRunning()) {
            platform.songsData.transfer = platform.transferServer.status();
            if (platform.songsData.transfer.lastTransferMs > 0) {
                metrics.songTransferMs = platform.songsData.transfer.lastTransferMs;
            }
            if (platform.songsData.transfer.installedCount != lastTransferInstalledCount) {
                lastTransferInstalledCount = platform.songsData.transfer.installedCount;
                refreshSongsLibrary(true);
            }
        }

        // Poll background Update Manager worker (non-blocking)
        if (platform.updatesData.busy) {
            platform.updatesData.progress = platform.updateWorker.progress();
            if (platform.updateWorker.hasFinished()) {
                if (platform.updateWorker.job() == update::UpdateWorker::JobKind::Check) {
                    update::CheckReport cr;
                    if (platform.updateWorker.takeCheckResult(cr)) {
                        metrics.updateCheckMs = cr.checkDurationMs;
                        platform.updatesData.report = std::move(cr);
                        platform.updatesData.hasCheck = true;
                        platform.updatesData.hasMessage = true;
                        bool anyErr =
                            platform.updatesData.report.launcher.status ==
                                update::UpdateStatus::UnableToCheck ||
                            platform.updatesData.report.launcher.status ==
                                update::UpdateStatus::IncompatibleUpdate;
                        platform.updatesData.messageIsError = anyErr;
                        platform.updatesData.messageIsOk = !anyErr;
                        platform.updatesData.messageText =
                            platform.updatesData.report.launcher.statusDetail;
                    }
                } else if (platform.updateWorker.job() == update::UpdateWorker::JobKind::Install) {
                    update::InstallResult ir;
                    if (platform.updateWorker.takeInstallResult(ir)) {
                        metrics.updateDownloadMs = ir.downloadMs;
                        metrics.updateInstallMs = ir.verifyMs + ir.installMs;
                        platform.updatesData.lastInstall = ir;
                        platform.updatesData.restartReady = ir.ok && ir.restartReady;
                        platform.updatesData.hasMessage = true;
                        platform.updatesData.messageIsError =
                            !ir.ok && ir.error != update::UpdateError::Cancelled;
                        platform.updatesData.messageIsOk = ir.ok;
                        platform.updatesData.messageText =
                            ir.detail.empty() ? update::UpdateManager::errorLabel(ir.error)
                                              : ir.detail;
                        if (platform.updatesData.restartReady) {
                            nav.updatesAction = 1; // Focus Restart button
                        }
                    }
                }
                platform.updatesData.busy = false;
                platform.updatesData.checking = false;
                platform.updatesData.installing = false;
            }
        }

        padUpdate(&pad);
        auto b = padGetButtons(&pad);
        auto stick = padGetStickPos(&pad, 0);
        auto before = now();
        int oldSel = nav.selected;
        int oldAct = nav.statusAction;
        int oldSRow = nav.settingsRow;
        int oldSAct = nav.settingsAction;
        int oldSong = nav.songIndex;
        int oldSongAct = nav.songsAction;
        int oldUpdAct = nav.updatesAction;
        int oldAchIdx = nav.achIndex;
        int oldAchFlt = nav.achFilter;
        auto action = nav.step(
            {padIsConnected(&pad), bool(b & HidNpadButton_Up), bool(b & HidNpadButton_Down),
             bool(b & HidNpadButton_Left), bool(b & HidNpadButton_Right),
             bool(b & HidNpadButton_A), bool(b & HidNpadButton_B), bool(b & HidNpadButton_Plus),
             bool(b & HidNpadButton_X), bool(b & HidNpadButton_Y), stick.y, stick.x},
            before / 1000, platform.statusData.verifying,
            int(platform.songsData.library.songs.size()), platform.updatesData.busy,
            platform.updatesData.restartReady, int(platform.achData.filteredIndices.size()));

        if (!nav.connected && platform.transferServer.isRunning()) {
            platform.transferServer.stop();
            platform.songsData.transfer = platform.transferServer.status();
        }
        if (!nav.connected && platform.updatesData.busy) {
            platform.updateWorker.requestCancel();
        }
        if (!nav.connected && preLaunchPending) {
            cancelVerification();
        }
        if (preLaunchPending && (b & HidNpadButton_B)) {
            cancelVerification();
        }

        if (nav.backupConfirm &&
            (v.backupData.token.empty() || (nav.backupAction == 1 && !v.backupData.available))) {
            nav.backupConfirm = false;
            if (!v.backupData.token.empty()) v.backupData.status = backup::Status::Invalid;
        }
        if (action == ui::Intent::backupCancel && !bw.job.committing) bw.job.cancel = true;
        if (action == ui::Intent::backupInspect) startBackup(backup::Action::Inspect);
        if (action == ui::Intent::backupCreate) startBackup(backup::Action::Create);
        if (action == ui::Intent::backupRestore) startBackup(backup::Action::Restore);
        if ((action == ui::Intent::launch || action == ui::Intent::openSettings) &&
            bw.job.pending()) {
            nav.selected = 6;
            nav.detail = true;
            nav.backupConfirm = false;
            startBackup(backup::Action::Inspect);
            action = ui::Intent::none;
        }
        if (action == ui::Intent::exit) {
            platform.updateWorker.stopAndJoin();
            platform.transferServer.stop();
            cancelVerification();
            core.handle(Action::quit);
            break;
        }
        if (action == ui::Intent::stats) {
            platform.updateWorker.stopAndJoin();
            platform.transferServer.stop();
            cancelVerification();
            metrics.display(pad, platform, false);
            return 0;
        }
        if (action == ui::Intent::verify) {
            startVerification(false);
        } else if (action == ui::Intent::cancel) {
            cancelVerification();
        } else if (action == ui::Intent::refresh) {
            startAsyncRefresh();
            if (nav.detail && nav.selected == 2) loadSettingsState();
            if (nav.detail && nav.selected == 3) refreshSongsLibrary(false);
            if (nav.detail && nav.selected == 5) loadAchievementsState();
        } else if (action == ui::Intent::openSettings) {
            loadSettingsState();
        } else if (action == ui::Intent::openSongs || action == ui::Intent::songsRefresh) {
            refreshSongsLibrary(false);
        } else if (action == ui::Intent::songsStartTransfer) {
            if (platform.userRootOverride.empty() && platform.statusData.hasReport &&
                !platform.statusData.report.userRootPath.empty()) {
                platform.songMgr.setUserRoot(platform.statusData.report.userRootPath);
            }
            lastTransferInstalledCount = 0;
            songs::TransferConfig tcfg{};
            tcfg.bindLoopbackOnly = false;
            tcfg.preferredPort = 8080;
            bool ok = platform.transferServer.start(tcfg);
            platform.songsData.transfer = platform.transferServer.status();
            if (!ok) {
                platform.songsData.hasMessage = true;
                platform.songsData.messageIsError = true;
                platform.songsData.messageIsOk = false;
                platform.songsData.messageText = platform.songsData.transfer.lastMessage.empty()
                                                     ? app::text(Key::songServerErr)
                                                     : platform.songsData.transfer.lastMessage;
            }
        } else if (action == ui::Intent::songsStopTransfer) {
            platform.transferServer.stop();
            platform.songsData.transfer = platform.transferServer.status();
            refreshSongsLibrary(false);
        } else if (action == ui::Intent::songsDeleteConfirm) {
            if (nav.songIndex >= 0 &&
                size_t(nav.songIndex) < platform.songsData.library.songs.size()) {
                std::string targetDir =
                    platform.songsData.library.songs[size_t(nav.songIndex)].dirName;
                u64 t0 = now();
                auto dres = platform.songMgr.deleteSong(targetDir);
                metrics.songDeleteUs = now() - t0;
                refreshSongsLibrary(true);
                platform.songsData.hasMessage = true;
                if (dres.error == songs::SongError::Ok) {
                    platform.songsData.messageIsError = false;
                    platform.songsData.messageIsOk = true;
                    platform.songsData.messageText = app::text(Key::songDelOk);
                } else {
                    platform.songsData.messageIsError = true;
                    platform.songsData.messageIsOk = false;
                    platform.songsData.messageText = songs::SongManager::errorLabel(dres.error);
                }
            }
        } else if (action == ui::Intent::settingsToggle) {
            auto &sd = platform.settingsData;
            if (!sd.loadFailed) {
                sd.hasMessage = false;
                sd.messageIsError = false;
                sd.messageIsOk = false;
                if (nav.settingsRow == 0) {
                    sd.draft.controlMode = settings::SettingsManager::nextControlMode(
                        sd.draft.controlMode, nav.lastToggleDir, sd.guitarTap);
                    if (sd.draft.controlMode == settings::ControlMode::Controller) {
                        sd.draft.motionWhammy = false;
                        sd.draft.motionStarPower = false;
                    }
                } else if (nav.settingsRow == 1) {
                    if (sd.draft.controlMode == settings::ControlMode::Controller) {
                        sd.draft.controlMode = settings::ControlMode::GuitarStrumming;
                        sd.draft.motionWhammy = true;
                    } else {
                        sd.draft.motionWhammy = !sd.draft.motionWhammy;
                    }
                } else if (nav.settingsRow == 2) {
                    if (sd.motionSensitivity) {
                        sd.draft.whammySensitivityPct = settings::SettingsManager::stepSensitivity(
                            sd.draft.whammySensitivityPct, nav.lastToggleDir);
                    } else {
                        sd.hasMessage = true;
                        sd.messageKey = Key::setSensLockedNotice;
                    }
                } else if (nav.settingsRow == 3) {
                    if (sd.draft.controlMode == settings::ControlMode::Controller) {
                        sd.draft.controlMode = settings::ControlMode::GuitarStrumming;
                        sd.draft.motionStarPower = true;
                    } else {
                        sd.draft.motionStarPower = !sd.draft.motionStarPower;
                    }
                } else if (nav.settingsRow == 4) {
                    if (sd.motionSensitivity) {
                        sd.draft.starPowerSensitivityPct =
                            settings::SettingsManager::stepSensitivity(
                                sd.draft.starPowerSensitivityPct, nav.lastToggleDir);
                    } else {
                        sd.hasMessage = true;
                        sd.messageKey = Key::setSensLockedNotice;
                    }
                } else if (nav.settingsRow == 5) {
                    if (sd.crossLanguageSaves) {
                        sd.draft.languageId = settings::SettingsManager::nextLanguage(
                            sd.draft.languageId, nav.lastToggleDir);
                    } else {
                        sd.hasMessage = true;
                        sd.messageKey = Key::setLangNotice;
                    }
                }
            }
        } else if (action == ui::Intent::settingsResetSensitivity) {
            auto &sd = platform.settingsData;
            if (!sd.loadFailed) {
                if (sd.motionSensitivity) {
                    sd.draft.whammySensitivityPct = settings::kSensitivityDefaultPct;
                    sd.draft.starPowerSensitivityPct = settings::kSensitivityDefaultPct;
                    sd.hasMessage = true;
                    sd.messageIsError = false;
                    sd.messageIsOk = true;
                    sd.messageKey = Key::setSensResetOk;
                } else {
                    sd.hasMessage = true;
                    sd.messageIsError = false;
                    sd.messageIsOk = false;
                    sd.messageKey = Key::setSensLockedNotice;
                }
            }
        } else if (action == ui::Intent::settingsApply) {
            auto &sd = platform.settingsData;
            if (!sd.loadFailed) {
                if (!sd.hasPending()) {
                    sd.hasMessage = true;
                    sd.messageIsError = false;
                    sd.messageIsOk = false;
                    sd.messageKey = Key::setNoChanges;
                } else {
                    u64 t0 = now();
                    auto res = platform.settingsMgr.apply(sd.draft, platform.settingsBaselineSha);
                    metrics.settingsApplyUs = now() - t0;
                    if (res.error == settings::SettingsError::Ok) {
                        sd.saved = sd.draft;
                        platform.settingsBaselineSha = res.newSha256;
                        sd.hasBackup = true;
                        sd.hasMessage = true;
                        sd.messageIsError = false;
                        sd.messageIsOk = true;
                        sd.messageKey = Key::setSavedOk;
                    } else {
                        if (res.error == settings::SettingsError::ExternalModification) {
                            loadSettingsState();
                        }
                        sd.hasMessage = true;
                        sd.messageIsError = true;
                        sd.messageIsOk = false;
                        sd.messageKey = mapSettingsErrorKey(res.error);
                    }
                }
            }
        } else if (action == ui::Intent::settingsDiscard) {
            auto &sd = platform.settingsData;
            if (!sd.loadFailed) {
                sd.draft = sd.saved;
                sd.hasMessage = true;
                sd.messageIsError = false;
                sd.messageIsOk = false;
                sd.messageKey = Key::setDiscardedOk;
            }
        } else if (action == ui::Intent::settingsRestore) {
            auto &sd = platform.settingsData;
            u64 t0 = now();
            auto res = platform.settingsMgr.restorePrevious();
            metrics.settingsRestoreUs = now() - t0;
            if (res.error == settings::SettingsError::Ok) {
                loadSettingsState();
                sd.hasMessage = true;
                sd.messageIsError = false;
                sd.messageIsOk = true;
                sd.messageKey = Key::setRestoredOk;
            } else {
                sd.hasMessage = true;
                sd.messageIsError = true;
                sd.messageIsOk = false;
                sd.messageKey = mapSettingsErrorKey(res.error);
            }
        } else if (action == ui::Intent::openUpdates) {
            if (!platform.updatesData.busy) {
                platform.updatesData.hasMessage = false;
                platform.updatesData.messageIsError = false;
                platform.updatesData.messageIsOk = false;
                platform.updatesData.messageText.clear();
            }
        } else if (action == ui::Intent::updatesCheck) {
            if (!platform.updatesData.busy) {
                platform.updatesData.busy = true;
                platform.updatesData.checking = true;
                platform.updatesData.installing = false;
                platform.updatesData.hasMessage = false;
                platform.updatesData.messageIsError = false;
                platform.updatesData.messageIsOk = false;
                platform.updatesData.messageText.clear();
                platform.updateWorker.startCheck(platform.updateMgr, platform.statusData.report);
            }
        } else if (action == ui::Intent::updatesInstall) {
            if (!platform.updatesData.busy && platform.updatesData.hasCheck &&
                platform.updatesData.report.launcher.directInstallSupported &&
                platform.updatesData.report.launcher.status ==
                    update::UpdateStatus::UpdateAvailable) {
                platform.updatesData.busy = true;
                platform.updatesData.checking = false;
                platform.updatesData.installing = true;
                platform.updatesData.hasMessage = false;
                platform.updatesData.messageIsError = false;
                platform.updatesData.messageIsOk = false;
                platform.updatesData.messageText.clear();
                platform.updateWorker.startInstall(platform.updateMgr,
                                                   platform.updatesData.report.launcher);
            } else if (!platform.updatesData.busy) {
                platform.updatesData.hasMessage = true;
                platform.updatesData.messageIsError = false;
                platform.updatesData.messageIsOk = false;
                platform.updatesData.messageText = app::text(Key::updNoInstall);
            }
        } else if (action == ui::Intent::updatesCancel) {
            if (platform.updatesData.busy) {
                platform.updateWorker.requestCancel();
            }
        } else if (action == ui::Intent::updatesRestart) {
            if (!platform.updatesData.busy && platform.updatesData.restartReady) {
                if (platform.restartSelf()) {
                    return 0;
                }
                platform.updatesData.hasMessage = true;
                platform.updatesData.messageIsError = true;
                platform.updatesData.messageIsOk = false;
                platform.updatesData.messageText = app::text(Key::failed);
            }
        } else if (action == ui::Intent::openAchievements ||
                   action == ui::Intent::achievementsRefresh) {
            loadAchievementsState();
        } else if (action == ui::Intent::achievementsFilter) {
            rebuildAchFilter();
        } else if (action == ui::Intent::launch) {
            platform.updateWorker.stopAndJoin();
            platform.transferServer.stop();
            auto st = statusOf(core);
            bool launchEligible = (st == Key::ready || st == Key::checking);
            if (launchEligible) {
                if (!platform.application() || !platform.nextLoad()) {
                    core.handle(Action::refresh);
                } else {
                    startVerification(true);
                }
            }
        }

        present(false);
        auto end = now();
        if (!metrics.ready && nav.connected)
            metrics.ready = end - start;
        bool moved = (oldSel != nav.selected || oldAct != nav.statusAction ||
                      oldSRow != nav.settingsRow || oldSAct != nav.settingsAction ||
                      oldSong != nav.songIndex || oldSongAct != nav.songsAction ||
                      oldUpdAct != nav.updatesAction || oldAchIdx != nav.achIndex ||
                      oldAchFlt != nav.achFilter);
        metrics.frame(end,
                      nav.connected && !b && std::abs(stick.y) < 9500 && std::abs(stick.x) < 9500,
                      moved ? before : 0,
                      platform.statusData.verifying || platform.transferServer.isRunning() ||
                          platform.updatesData.busy || nav.backupBusy);
    }
    return platform.close() ? 0 : 1;
}
