#include "ui/view.hpp"
#include <algorithm>
#include <malloc.h>
extern "C" const unsigned char ui_start[], ui_end[];
#include <switch.h>
#include "app/core.hpp"
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#ifdef MEASURE
#include <netinet/in.h>
#endif

namespace {
using namespace app;
bool matches(FILE *file, size_t expected, const char *sha) {
    static unsigned char buf[65536];
    Sha256Context ctx;
    sha256ContextCreate(&ctx);
    size_t total = 0;
    while (auto n = fread(buf, 1, sizeof buf, file)) {
        if (n > expected - total)
            return false;
        sha256ContextUpdate(&ctx, buf, n);
        total += n;
    }
    if (ferror(file) || total != expected)
        return false;
    unsigned char raw[32];
    sha256ContextGetHash(&ctx, raw);
    char hex[65];
    for (int i = 0; i < 32; ++i)
        snprintf(hex + i * 2, 3, "%02x", raw[i]);
    return strcmp(hex, sha) == 0;
}

struct Switch final : Services {
    ui::View view;
    bool close() {
        view.close();
        for (auto &s : view.sprites)
            if (s.image)
                return false;
        return !view.window && !view.renderer && !SDL_WasInit(0);
    }
    bool application() const override { return appletGetAppletType() == AppletType_Application; }
    bool nextLoad() const override { return envHasNextLoad(); }
    Key inspect() override {
        auto *file = fopen(target, "rb");
        if (!file)
            return errno == ENOENT ? Key::missing : Key::invalid;
        bool valid =
            matches(file, 65734710, "cdc70107d79b70643365ddf0d8527a2b7cbca4c5e99371ada88fcbad76d976d7");
        fclose(file);
        if (!valid)
            return Key::invalid;
        struct stat st{};
        if (stat("sdmc:/switch/gh3-nx/game/DATA", &st) || !S_ISDIR(st.st_mode))
            return Key::data;
        file = fopen("sdmc:/switch/gh3-nx/game/default.xex", "rb");
        if (!file)
            return Key::data;
        valid =
            matches(file, 10858496, "dd2ca1ab1452c69d06484653fac43d5b3efe5c4bfa87655bf8dddfa6429b873e");
        fclose(file);
        return valid ? Key::ready : Key::data;
    }
    uint32_t queue(const char *path, const char *argv) override {
        if (!close())
            return 1;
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
            " --input_guitar_alt=false --input_xbox_layout=false"
            " --gh3_swap_capture_path=sdmc:/switch/p2-%llu.bin --log_file=sdmc:/switch/p2-%llu.log",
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
    unsigned frames = 0, moves = 0;
    u64 last = 0, total = 0, response = 0, init = 0, load = 0, ready = 0, idleStart = 0, ticks = 0;
    double cpu = -1;
    void frame(u64 end, bool idle, u64 moved) {
        if (moved) {
            response += end - moved;
            ++moves;
        }
        if (last && frames < times.size()) {
            times[frames++] = end - last;
            total += end - last;
        }
        last = end;
        if (!idle)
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
        printf("  %s   %.1f / %.1f / %.1f\n", text(Key::startup), init / 1e3, load / 1e3, ready / 1e3);
        printf("  %s   %.2f / %.2f\n", text(Key::memory), heap / 1048576., mem / 1048576.);
        printf("  %s   %u / %.3f\n", text(Key::response), moves, moves ? response / 1e3 / moves : 0.);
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
int main() {
    const auto start = now();
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    Switch platform;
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
        v.draw(nav, statusOf(core), checking);
        SDL_RenderPresent(v.renderer);
    };
    present(true);
    core.handle(Action::refresh);
    while (appletMainLoop()) {
        SDL_Event event;
        while (SDL_PollEvent(&event))
            if (event.type == SDL_QUIT)
                return 0;
        padUpdate(&pad);
        auto b = padGetButtons(&pad);
        auto y = padGetStickPos(&pad, 0).y;
        auto before = now();
        int old = nav.selected;
        auto action =
            nav.step({padIsConnected(&pad), bool(b & HidNpadButton_Up), bool(b & HidNpadButton_Down),
                      bool(b & HidNpadButton_A), bool(b & HidNpadButton_B), bool(b & HidNpadButton_Plus),
                      bool(b & HidNpadButton_X), bool(b & HidNpadButton_Y), y},
                     before / 1000);
        if (action == ui::Intent::exit) {
            core.handle(Action::quit);
            break;
        }
        if (action == ui::Intent::stats) {
            metrics.display(pad, platform, false);
            return 0;
        }
        if (action == ui::Intent::launch && statusOf(core) != Key::ready)
            action = ui::Intent::none;
        if (action == ui::Intent::refresh || action == ui::Intent::launch) {
            present(true);
            core.handle(action == ui::Intent::launch ? Action::launch : Action::refresh);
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
            nav.connected = false;
            metrics.last = metrics.idleStart = 0;
            continue;
        }
        present(false);
        auto end = now();
        if (!metrics.ready && nav.connected)
            metrics.ready = end - start;
        metrics.frame(end, nav.connected && !b && std::abs(y) < 9500, old != nav.selected ? before : 0);
    }
    return platform.close() ? 0 : 1;
}
