#include "app/core.hpp"
#include <cstdio>

struct Desktop final : app::Services {
    bool application() const override { return false; }
    bool nextLoad() const override { return false; }
    app::Key inspect() override { return app::Key::missing; }
    uint32_t queue(const char*, const char*) override { return 1; }
};

int main() {
    Desktop platform;
    app::Core core(platform);
    core.handle(app::Action::refresh);
    core.handle(app::Action::quit);
    for (unsigned i = 0; i < core.count(); ++i) std::puts(app::text(core.event(i)));
    return core.finished() ? 0 : 1;
}
