#pragma once
#include <cstdint>

namespace ui {
struct Input {
    bool connected = true, up = false, down = false, accept = false, back = false, quit = false,
         refresh = false, stats = false;
    int stick = 0;
};
enum class Intent { none, refresh, launch, exit, stats };
struct Navigation {
    int selected = 0;
    bool detail = false, connected = false;
    Intent step(Input in, uint64_t ms) {
        if (!in.connected) {
            connected = false;
            detail = false;
            direction = 0;
            return Intent::none;
        }
        int threshold = direction ? 9500 : 16500;
        int dir = int(in.down || in.stick < -threshold) - int(in.up || in.stick > threshold);
        bool neutral =
            !dir && !in.up && !in.down && !in.accept && !in.quit && !in.back && !in.refresh && !in.stats;
        if (!connected) {
            connected = neutral;
            previous = {};
            return Intent::none;
        }
        auto prev = previous;
        previous = in;
        if (in.quit && !prev.quit)
            return Intent::exit;
        if (in.back && !prev.back) {
            detail = false;
            return Intent::none;
        }
        if (in.stats && !prev.stats)
            return Intent::stats;
        if (in.refresh && !prev.refresh)
            return Intent::refresh;
        if (!detail && dir && (direction != dir || ms >= repeat)) {
            selected = (selected + dir + 8) % 8;
            repeat = ms + (direction == dir ? 130 : 370);
        }
        direction = dir;
        if (!dir && !in.up && !in.down && in.accept && !prev.accept && !in.back) {
            if (!detail)
                detail = true;
            else if (selected == 0)
                return Intent::launch;
        }
        return Intent::none;
    }

  private:
    Input previous{};
    uint64_t repeat = 0;
    int direction = 0;
};
} // namespace ui
