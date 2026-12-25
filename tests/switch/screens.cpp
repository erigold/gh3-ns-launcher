// Visual fixtures only. Never inspect, write to or queue the game.
#include "ui/view.hpp"
#include <switch.h>
extern "C" const unsigned char ui_start[], ui_end[];
int main() {
    using K = app::Key;
    constexpr K states[] = {K::missingFile, K::badNro, K::badData, K::notApp, K::noNext, K::failed};
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    ui::View v;
    if (!v.open() || !v.load(ui_start, uintptr_t(ui_end) - uintptr_t(ui_start)))
        return 1;
    ui::Navigation nav;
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
        v.draw(nav, states[i % 6]);
        SDL_RenderPresent(v.renderer);
    }
}
