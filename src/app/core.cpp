#include "core.hpp"

namespace app {
void Core::record(Key key) {
    if (used == log.size()) {
        for (unsigned i = 1; i < used; ++i) log[i - 1] = log[i];
        --used;
    }
    log[used++] = key;
}

void Core::handle(Action action) {
    if (done) return;
    code = 0;
    if (action == Action::quit) {
        done = true;
        return record(Key::exit);
    }
    const Key status = services.inspect();
    record(status);
    if (!services.application()) return record(Key::blocked);
    if (!services.nextLoad()) return record(Key::unavailable);
    if (status != Key::ready || action != Action::launch) return;
    code = services.queue(target, target);
    done = code == 0;
    record(done ? Key::queued : Key::failed);
}
}
