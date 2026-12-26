#pragma once
#include "install/manager.hpp"
#include <atomic>
#include <memory>

#ifdef __SWITCH__
#include <switch.h>
#else
#include <thread>
#endif

namespace install {

class VerificationWorker {
public:
    VerificationWorker() = default;
    ~VerificationWorker() { stopAndJoin(); }

    VerificationWorker(const VerificationWorker&) = delete;
    VerificationWorker& operator=(const VerificationWorker&) = delete;

    bool start(const Manager& manager, const DiscoveryConfig& config = {}) {
        return startInternal(manager, config, false);
    }

    bool startDiscover(const Manager& manager, const DiscoveryConfig& config = {}) {
        return startInternal(manager, config, true);
    }

    void requestCancel() {
        cancelled_.store(true, std::memory_order_relaxed);
        if (job_) job_->cancel();
    }

    bool running() const { return active_ && !finished_.load(std::memory_order_acquire); }

    bool isDiscoverOnly() const { return discoverOnly_; }

    bool hasFinished() const { return active_ && finished_.load(std::memory_order_acquire); }

    VerificationProgress progress() const {
        VerificationProgress p;
        p.phase = static_cast<VerificationPhase>(phase_.load(std::memory_order_relaxed));
        p.bytesDone = bytesDone_.load(std::memory_order_relaxed);
        p.bytesTotal = bytesTotal_.load(std::memory_order_relaxed);
        p.filesChecked = filesChecked_.load(std::memory_order_relaxed);
        p.filesTotal = filesTotal_.load(std::memory_order_relaxed);
        p.cancelled = cancelled_.load(std::memory_order_relaxed);
        return p;
    }

    bool takeResult(InstallationReport& out) {
        if (!hasFinished()) return false;
        joinThread();
        if (discoverOnly_) {
            out = std::move(discoverReport_);
        } else if (job_) {
            out = job_->report();
            job_.reset();
        }
        active_ = false;
        return true;
    }

    void stopAndJoin() {
        if (!active_) return;
        requestCancel();
        joinThread();
        job_.reset();
        active_ = false;
    }

private:
    bool startInternal(const Manager& manager, const DiscoveryConfig& config, bool discoverOnly) {
        stopAndJoin();
        managerPtr_ = &manager;
        config_ = config;
        discoverOnly_ = discoverOnly;
        discoverReport_ = {};
        if (!discoverOnly_) {
            job_ = std::make_unique<VerificationJob>(manager, config);
        }
        phase_.store(static_cast<int>(VerificationPhase::Discovering), std::memory_order_relaxed);
        bytesDone_.store(0, std::memory_order_relaxed);
        bytesTotal_.store(0, std::memory_order_relaxed);
        filesChecked_.store(0, std::memory_order_relaxed);
        filesTotal_.store(static_cast<unsigned>(manager.manifest().coreDataFileCount),
                          std::memory_order_relaxed);
        cancelled_.store(false, std::memory_order_relaxed);
        finished_.store(false, std::memory_order_release);
        active_ = true;

#ifdef __SWITCH__
        // Run read-only hashing/discovery worker on core 1 so core 0 UI stays at 60 FPS.
        Result rc = threadCreate(&thread_, &VerificationWorker::switchEntry, this, nullptr,
                                 64 * 1024, 0x30, 1);
        if (R_FAILED(rc)) {
            rc = threadCreate(&thread_, &VerificationWorker::switchEntry, this, nullptr, 64 * 1024,
                              0x30, -2);
        }
        if (R_FAILED(rc)) {
            active_ = false;
            job_.reset();
            return false;
        }
        rc = threadStart(&thread_);
        if (R_FAILED(rc)) {
            threadClose(&thread_);
            active_ = false;
            job_.reset();
            return false;
        }
#else
        thread_ = std::thread(&VerificationWorker::run, this);
#endif
        return true;
    }

#ifdef __SWITCH__
    static void switchEntry(void* arg) { static_cast<VerificationWorker*>(arg)->run(); }
#endif

    void run() {
        if (discoverOnly_) {
            discoverReport_ = managerPtr_->discover(config_);
            phase_.store(static_cast<int>(VerificationPhase::Completed), std::memory_order_relaxed);
            finished_.store(true, std::memory_order_release);
            return;
        }
        while (job_->step(65536)) {
            auto p = job_->progress();
            phase_.store(static_cast<int>(p.phase), std::memory_order_relaxed);
            bytesDone_.store(p.bytesDone, std::memory_order_relaxed);
            bytesTotal_.store(p.bytesTotal, std::memory_order_relaxed);
            filesChecked_.store(p.filesChecked, std::memory_order_relaxed);
            filesTotal_.store(p.filesTotal, std::memory_order_relaxed);
            cancelled_.store(p.cancelled, std::memory_order_relaxed);
        }
        auto p = job_->progress();
        phase_.store(static_cast<int>(p.phase), std::memory_order_relaxed);
        bytesDone_.store(p.bytesDone, std::memory_order_relaxed);
        bytesTotal_.store(p.bytesTotal, std::memory_order_relaxed);
        filesChecked_.store(p.filesChecked, std::memory_order_relaxed);
        filesTotal_.store(p.filesTotal, std::memory_order_relaxed);
        cancelled_.store(p.cancelled, std::memory_order_relaxed);
        finished_.store(true, std::memory_order_release);
    }

    void joinThread() {
#ifdef __SWITCH__
        if (active_) {
            threadWaitForExit(&thread_);
            threadClose(&thread_);
        }
#else
        if (thread_.joinable()) thread_.join();
#endif
    }

    const Manager* managerPtr_ = nullptr;
    DiscoveryConfig config_{};
    bool discoverOnly_ = false;
    InstallationReport discoverReport_{};
    std::unique_ptr<VerificationJob> job_;
    std::atomic<int> phase_{static_cast<int>(VerificationPhase::Idle)};
    std::atomic<uint64_t> bytesDone_{0};
    std::atomic<uint64_t> bytesTotal_{0};
    std::atomic<unsigned> filesChecked_{0};
    std::atomic<unsigned> filesTotal_{0};
    std::atomic<bool> cancelled_{false};
    std::atomic<bool> finished_{false};
    bool active_ = false;
#ifdef __SWITCH__
    Thread thread_{};
#else
    std::thread thread_;
#endif
};

} // namespace install
