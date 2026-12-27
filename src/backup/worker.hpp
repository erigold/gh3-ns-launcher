#pragma once
#include "backup/manager.hpp"
#include <switch.h>
namespace backup {
class Worker {
    Thread thread{};
    bool active = false;
    std::atomic<bool> done{false};
    Report result;
    static void run(void *arg) {
        auto &w = *static_cast<Worker *>(arg);
        w.result = w.job.run();
        w.done = true;
    }

  public:
    Job job;
    ~Worker() { join(); }
    void join() {
        if (!active) return;
        threadWaitForExit(&thread);
        threadClose(&thread);
        active = false;
    }
    bool start(Action action, const Report &report) {
        if (active) return false;
        job.expected = report.token;
        job.action = action;
        job.cancel = false;
        job.processed = 0;
        job.committing = false;
        done = false;
        if (R_FAILED(threadCreate(&thread, run, this, nullptr, 128 * 1024, 0x30, 1))) return false;
        if (R_FAILED(threadStart(&thread))) {
            threadClose(&thread);
            return false;
        }
        active = true;
        return true;
    }
    bool poll(Report &report) {
        if (!active || !done) return false;
        join();
        report = std::move(result);
        return true;
    }
};
} // namespace backup
