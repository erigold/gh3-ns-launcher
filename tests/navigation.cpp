#include "ui/navigation.hpp"
#include <cstdlib>
using namespace ui;
static void check(bool ok) {
    if (!ok)
        std::abort();
}
int main() {
    Navigation n;
    Input a, down, stick, back, off;
    a.accept = true;
    down.down = true;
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
    Input plus;
    plus.quit = true;
    check(n.step(plus, 700) == Intent::exit);
}
