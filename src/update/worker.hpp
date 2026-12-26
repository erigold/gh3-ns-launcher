#pragma once
#include "update/manager.hpp"
#include <atomic>
#include <mutex>
#include <thread>

namespace update {

// Non-blocking background worker for Check for Updates and Download & Install.
// Keeps the SDL2 renderer near 60 FPS during network, TLS, hashing, and SD I/O.
class UpdateWorker {
public:
    enum class JobKind { None, Check, Install };

    UpdateWorker() = default;
    ~UpdateWorker() { stopAndJoin(); }
    UpdateWorker(const UpdateWorker&) = delete;
    UpdateWorker& operator=(const UpdateWorker&) = delete;

    bool startCheck(UpdateManager& mgr, const install::InstallationReport& reportCopy) {
        stopAndJoin();
        cancel_.store(false);
        finished_.store(false);
        running_.store(true);
        job_ = JobKind::Check;
        setProgress({InstallPhase::Checking, 0, 0});
        thread_ = std::thread([this, &mgr, reportCopy]() {
            CheckReport r = mgr.checkForUpdates(&reportCopy, &cancel_);
            {
                std::lock_guard<std::mutex> lk(mu_);
                checkResult_ = std::move(r);
                hasCheckResult_ = true;
            }
            running_.store(false);
            finished_.store(true);
        });
        return true;
    }

    bool startInstall(UpdateManager& mgr, const ComponentUpdateInfo& launcherInfoCopy) {
        stopAndJoin();
        cancel_.store(false);
        finished_.store(false);
        running_.store(true);
        job_ = JobKind::Install;
        setProgress({InstallPhase::Downloading, 0, launcherInfoCopy.launcherManifest.size});
        thread_ = std::thread([this, &mgr, launcherInfoCopy]() {
            InstallResult r = mgr.downloadAndInstallLauncher(
                launcherInfoCopy, &cancel_, [this](const ProgressInfo& p) { setProgress(p); });
            {
                std::lock_guard<std::mutex> lk(mu_);
                installResult_ = std::move(r);
                hasInstallResult_ = true;
            }
            running_.store(false);
            finished_.store(true);
        });
        return true;
    }

    void requestCancel() { cancel_.store(true); }
    bool running() const { return running_.load(); }
    bool hasFinished() const { return finished_.load(); }
    JobKind job() const { return job_; }

    ProgressInfo progress() const {
        std::lock_guard<std::mutex> lk(mu_);
        return progress_;
    }

    bool takeCheckResult(CheckReport& out) {
        if (!finished_.load() || job_ != JobKind::Check) return false;
        if (thread_.joinable()) thread_.join();
        std::lock_guard<std::mutex> lk(mu_);
        if (!hasCheckResult_) return false;
        out = std::move(checkResult_);
        hasCheckResult_ = false;
        finished_.store(false);
        job_ = JobKind::None;
        return true;
    }

    bool takeInstallResult(InstallResult& out) {
        if (!finished_.load() || job_ != JobKind::Install) return false;
        if (thread_.joinable()) thread_.join();
        std::lock_guard<std::mutex> lk(mu_);
        if (!hasInstallResult_) return false;
        out = std::move(installResult_);
        hasInstallResult_ = false;
        finished_.store(false);
        job_ = JobKind::None;
        return true;
    }

    void stopAndJoin() {
        cancel_.store(true);
        if (thread_.joinable()) thread_.join();
        running_.store(false);
        finished_.store(false);
        job_ = JobKind::None;
        std::lock_guard<std::mutex> lk(mu_);
        hasCheckResult_ = false;
        hasInstallResult_ = false;
    }

private:
    void setProgress(const ProgressInfo& p) {
        std::lock_guard<std::mutex> lk(mu_);
        progress_ = p;
    }

    std::thread thread_;
    std::atomic<bool> cancel_{false};
    std::atomic<bool> running_{false};
    std::atomic<bool> finished_{false};
    JobKind job_ = JobKind::None;
    mutable std::mutex mu_;
    ProgressInfo progress_{};
    CheckReport checkResult_{};
    InstallResult installResult_{};
    bool hasCheckResult_ = false;
    bool hasInstallResult_ = false;
};

} // namespace update
