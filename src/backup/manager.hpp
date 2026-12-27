#pragma once
#include <atomic>
#include <cstdint>
#include <string>

namespace backup {
enum class Action { Inspect, Create, Restore };
enum class Status {
    Ready,
    Created,
    Restored,
    Recovered,
    Cancelled,
    Space,
    Invalid,
    Error,
    Blocked,
    Incompatible,
    Changed
};
struct Report {
    Status status = Status::Error;
    std::string root, date, token;
    unsigned categories = 0, count = 0, removed = 0;
    uint64_t bytes = 0, scanUs = 0, verifyUs = 0, totalUs = 0;
    bool available = false;
};
struct Job {
    std::string root, version, executable, expected, settingsJournal;
    std::string store = "sdmc:/switch/gh3-ns-launcher/backups/manual";
    Action action = Action::Inspect;
    std::atomic<bool> cancel{false}, committing{false};
    std::atomic<uint64_t> processed{0};
    bool (*fault)(const char *) = nullptr;
    bool fail(const char *point) const { return fault && fault(point); }
    Report run();
    bool pending() const;
    std::string directory() const;
};
} // namespace backup
