#include "ui/navigation.hpp"
#include <cstdlib>
using namespace ui;
static void check(bool ok) {
    if (!ok)
        std::abort();
}
int main() {
    Navigation n;
    Input a, down, left, right, stick, back, off;
    a.accept = true;
    down.down = true;
    left.left = true;
    right.right = true;
    stick.stick = 22000;
    back.back = true;
    off.connected = false;
    n.step(a, 0);
    check(!n.connected && !n.detail);
    n.step({}, 10);
    n.step(stick, 20);
    check(n.selected == 7);
    stick.stick = 10000;
    n.step(stick, 389);
    check(n.selected == 7);
    n.step(stick, 390);
    check(n.selected == 6);
    n.step(stick, 520);
    check(n.selected == 5);
    n.step({}, 530);
    for (int i = 0; i < 8; ++i) {
        int id = n.selected;
        n.step(a, 540);
        check(n.detail && n.step(a, 541) == Intent::none);
        n.step(down, 542);
        check(n.selected == id);
        n.step(back, 543);
        check(!n.detail);
        n.step({}, 544);
        n.step(down, 545);
        check(n.selected == (id + 1) % 8);
        n.step({}, 546);
    }
    n.step(a, 600);
    n.step(off, 610);
    check(!n.connected && !n.detail);
    n.step(a, 620);
    n.step({}, 630);
    check(n.connected && !n.detail);
    n.selected = 0;
    n.step(a, 640);
    check(n.detail);
    n.step({}, 650);
    check(n.step(a, 660) == Intent::launch);
    check(n.step(a, 670) == Intent::none);
    n.step(back, 680);
    down.accept = true;
    n.step(down, 690);
    check(!n.detail);
    n.step({}, 691);
    down.up = true;
    n.step(down, 692);
    check(!n.detail);
    Input x, y;
    x.refresh = true;
    y.stats = true;
    check(n.step(x, 693) == Intent::refresh);
    check(n.step(x, 694) == Intent::none);
    check(n.step(y, 695) == Intent::stats);

    // Phase 3: Installation Status action navigation (Verify / Cancel / Refresh / Back)
    n.step({}, 700);
    n.selected = 1;
    n.step(a, 710);
    check(n.detail && n.statusAction == 0);
    n.step({}, 720);
    check(n.step(a, 730, false) == Intent::verify);
    n.step({}, 740);
    check(n.step(a, 750, true) == Intent::cancel);
    n.step({}, 760);
    n.step(right, 770, true);
    check(n.statusAction == 1);
    n.step({}, 780);
    check(n.step(a, 790, false) == Intent::refresh);
    n.step({}, 800);
    n.step(right, 810, false);
    check(n.statusAction == 2);
    n.step({}, 820);
    check(n.step(a, 830, false) == Intent::none && !n.detail);
    n.step({}, 840);
    n.step(a, 850);
    check(n.detail && n.statusAction == 0);
    n.step({}, 860);
    n.step(left, 870);
    check(n.statusAction == 2);
    n.step({}, 875);
    n.step(back, 880);

    // Phase 4: Settings screen navigation (rows 0..4, toggle, actions Apply/Discard/Restore/Back)
    n.step({}, 885);
    n.selected = 2;
    check(n.step(a, 890) == Intent::openSettings && n.detail && n.settingsRow == 0);
    n.step({}, 895);
    check(n.step(a, 900) == Intent::settingsToggle);
    n.step({}, 905);
    check(n.step(right, 910) == Intent::settingsToggle);
    n.step({}, 915);
    Input downOnly;
    downOnly.down = true;
    for (int r = 1; r <= 4; ++r) {
        n.step(downOnly, 920 + r * 10);
        check(n.settingsRow == r);
        n.step({}, 925 + r * 10);
    }
    check(n.step(a, 980) == Intent::settingsApply);
    n.step({}, 985);
    n.step(right, 990);
    check(n.settingsAction == 1);
    n.step({}, 995);
    check(n.step(a, 1000) == Intent::settingsDiscard);
    n.step({}, 1005);
    n.step(right, 1010);
    check(n.settingsAction == 2);
    n.step({}, 1015);
    check(n.step(a, 1020) == Intent::settingsRestore);
    n.step({}, 1025);
    n.step(right, 1030);
    check(n.settingsAction == 3);
    n.step({}, 1035);
    check(n.step(a, 1040) == Intent::none && !n.detail);

    Input plus;
    plus.quit = true;
    check(n.step(plus, 1100) == Intent::exit);
}
