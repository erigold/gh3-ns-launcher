#include "app/core.hpp"
#include <cstdlib>
#include <string_view>
using namespace app;

static void check(bool value) { if (!value) std::abort(); }

struct Fake final : Services {
    Key state = Key::ready;
    bool mode = true, available = true;
    unsigned calls = 0, result = 0;
    bool application() const override { return mode; }
    bool nextLoad() const override { return available; }
    Key inspect() override { return state; }
    uint32_t queue(const char* path, const char* argv) override {
        check(std::string_view(path) == "sdmc:/switch/gh3-nx/gh3-nx.nro");
        check(std::string_view(argv) == path);
        ++calls;
        return result;
    }
};

int main() {
    Fake fake;
    Core core(fake);
    check(core.event(0) == Key::start);
    auto last = [&] { return core.event(core.count()-1); };
    for (auto key : {Key::missing, Key::invalid, Key::data}) {
        fake.state = key;
        core.handle(Action::launch);
        check(last() == key && !core.finished());
    }
    fake.state = Key::ready;
    fake.mode = false;
    core.handle(Action::launch);
    check(last() == Key::blocked);
    fake.mode = true;
    fake.available = false;
    core.handle(Action::launch);
    check(last() == Key::unavailable);
    fake.available = true;
    for (int i = 0; i < 100; ++i) core.handle(Action::refresh);
    check(core.count() == 5 && last() == Key::ready && !fake.calls);
    fake.result = 42;
    core.handle(Action::launch);
    check(core.error() == 42 && last() == Key::failed && !core.finished());
    fake.result = 0;
    core.handle(Action::launch);
    core.handle(Action::launch);
    core.handle(Action::quit);
    check(core.finished() && !core.error() && last() == Key::queued && fake.calls == 2);
    Core canceled(fake);
    canceled.handle(Action::quit);
    canceled.handle(Action::launch);
    check(canceled.finished() && fake.calls == 2);
    Catalog partial{};
    check(text(Key::title, partial) == text(Key::title));
    partial[0] = "fixture";
    check(std::string_view(text(Key::title, partial)) == "fixture");
}
