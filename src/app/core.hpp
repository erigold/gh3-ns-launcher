#pragma once
#include "catalog.hpp"
#include <cstdint>

namespace app {
inline constexpr char target[] = "sdmc:/switch/gh3-nx/gh3-nx.nro";
static_assert(sizeof(target) <= 512);
enum class Action { refresh, launch, quit };
struct Services {
    virtual bool application() const = 0;
    virtual bool nextLoad() const = 0;
    virtual Key inspect() = 0;
    virtual uint32_t queue(const char* path, const char* argv) = 0;
protected:
    ~Services() = default;
};

class Core {
public:
    explicit Core(Services& platform) : services(platform) { record(Key::start); }
    void handle(Action action);
    bool finished() const { return done; }
    uint32_t error() const { return code; }
    unsigned count() const { return used; }
    Key event(unsigned index) const { return log.at(index); }
private:
    void record(Key key);
    Services& services;
    std::array<Key, 5> log{};
    unsigned used = 0;
    uint32_t code = 0;
    bool done = false;
};
}
