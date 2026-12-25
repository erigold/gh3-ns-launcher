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
bool matches(FILE* file, size_t expected, const char* sha) {
    static unsigned char buf[65536];
    Sha256Context ctx;
    sha256ContextCreate(&ctx);
    size_t total = 0;
    while (auto n = fread(buf, 1, sizeof buf, file)) {
        if (n > expected - total) return false;
        sha256ContextUpdate(&ctx, buf, n);
        total += n;
    }
    if (ferror(file) || total != expected) return false;
    unsigned char raw[32];
    sha256ContextGetHash(&ctx, raw);
    char hex[65];
    for (int i = 0; i < 32; ++i) snprintf(hex + i*2, 3, "%02x", raw[i]);
    return strcmp(hex, sha) == 0;
}

struct Switch final : Services {
    bool application() const override { return appletGetAppletType() == AppletType_Application; }
    bool nextLoad() const override { return envHasNextLoad(); }
    Key inspect() override {
        auto* file = fopen(target, "rb");
        if (!file) return errno == ENOENT ? Key::missing : Key::invalid;
        bool valid = matches(file, 65734710,
            "cdc70107d79b70643365ddf0d8527a2b7cbca4c5e99371ada88fcbad76d976d7");
        fclose(file);
        if (!valid) return Key::invalid;
        struct stat st{};
        if (stat("sdmc:/switch/gh3-nx/game/DATA", &st) || !S_ISDIR(st.st_mode)) return Key::data;
        file = fopen("sdmc:/switch/gh3-nx/game/default.xex", "rb");
        if (!file) return Key::data;
        valid = matches(file, 10858496,
            "dd2ca1ab1452c69d06484653fac43d5b3efe5c4bfa87655bf8dddfa6429b873e");
        fclose(file);
        return valid ? Key::ready : Key::data;
    }
    uint32_t queue(const char* path, const char* argv) override {
#ifdef MEASURE
        // Private test build only. Use the nxlink sender and fresh output paths.
        const auto* ip = reinterpret_cast<const unsigned char*>(&__nxlink_host);
        if (!__nxlink_host.s_addr) return 1;
        char args[1024];
        auto id = static_cast<unsigned long long>(armGetSystemTick());
        int n = snprintf(args, sizeof args,
            "%s --gh3_audio_probe_host=%u.%u.%u.%u --gh3_audio_probe_port=28775"
            " --gh3_thermal_probe_port=28776 --gh3_switch_gpu_boost=false --switch_gpu_mhz=0"
            " --input_guitar_alt=false --input_xbox_layout=false"
            " --gh3_swap_capture_path=sdmc:/switch/p1-%llu.bin --log_file=sdmc:/switch/p1-%llu.log",
            argv, ip[0], ip[1], ip[2], ip[3], id, id);
        if (n < 0 || n >= int(sizeof args)) return 1;
        return envSetNextLoad(path, args);
#else
        return envSetNextLoad(path, argv);
#endif
    }
};

void draw(const Core& core, const Switch& platform, bool checking) {
    consoleClear();
    printf("\n  %s\n\n", text(Key::title));
#ifdef MEASURE
    printf("  %s\n", text(Key::trace));
#endif
    printf("  %s    %s\n  %s    %s\n  %s    %s\n\n",
           text(Key::mode), text(platform.application() ? Key::yes : Key::no),
           text(Key::next), text(platform.nextLoad() ? Key::yes : Key::no),
           text(Key::target), target);
    printf("  %s\n", text(Key::events));
    for (unsigned i = 0; i < core.count(); ++i) printf("    %s\n", text(core.event(i)));
    if (core.error()) printf("    0x%08x\n", unsigned(core.error()));
    if (!core.finished()) printf("\n  %s\n", text(checking ? Key::checking : Key::controls));
    consoleUpdate(nullptr);
}
}

int main() {
    if (!consoleInit(nullptr)) return 1;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    Switch platform;
    Core core(platform);
    draw(core, platform, true);
    core.handle(Action::refresh);
    draw(core, platform, false);
    padUpdate(&pad);
    while (!core.finished() && appletMainLoop()) {
        padUpdate(&pad);
        auto down = padGetButtonsDown(&pad);
        if (down & (HidNpadButton_Plus | HidNpadButton_B)) {
            core.handle(Action::quit);
        } else if (down & (HidNpadButton_A | HidNpadButton_X)) {
            draw(core, platform, true);
            core.handle(down & HidNpadButton_A ? Action::launch : Action::refresh);
        } else {
            svcSleepThread(16000000);
            continue;
        }
        draw(core, platform, false);
    }
    consoleExit(nullptr);
    return 0;
}
