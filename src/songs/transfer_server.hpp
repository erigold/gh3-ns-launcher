#pragma once
#include "songs/manager.hpp"
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace songs {

enum class TransferPhase {
    Stopped,
    Waiting,
    Receiving,
    Validating,
    Installed,
    Failed,
};

struct TransferStatus {
    bool running = false;
    TransferPhase phase = TransferPhase::Stopped;
    std::string ipAddress;
    uint16_t port = 0;
    std::string sessionCode;
    uint64_t bytesReceived = 0;
    uint64_t bytesTotal = 0;
    uint64_t lastTransferMs = 0;
    uint64_t lastValidateMs = 0;
    unsigned installedCount = 0;
    std::string lastTitle;
    std::string lastArtist;
    std::string lastMessage;
    bool lastWasError = false;

    unsigned percent() const {
        if (bytesTotal == 0) return 0;
        uint64_t p = (bytesReceived * 100ull) / bytesTotal;
        return p > 100ull ? 100u : static_cast<unsigned>(p);
    }
};

struct TransferConfig {
    bool bindLoopbackOnly = false; // true for host tests, false for Switch LAN
    uint16_t preferredPort = 8080; // 0 = ephemeral (host tests)
    std::string fixedSessionCode;  // empty = generate random 6-digit code
    ZipLimits zipLimits{};
};

class TransferServer {
  public:
    explicit TransferServer(SongManager &manager);
    ~TransferServer();

    TransferServer(const TransferServer &) = delete;
    TransferServer &operator=(const TransferServer &) = delete;

    bool start(const TransferConfig &cfg = TransferConfig{});
    void stop();
    bool isRunning() const { return running_.load(std::memory_order_acquire); }
    TransferStatus status() const;

    static const char *uploadPageHtml();

  private:
    void workerLoop();
    void handleClient(int clientFd);
    void sendHttpResponse(int fd, int code, const char *statusText, const char *contentType,
                          std::string_view body);
    static std::string generateSessionCode();
    static std::string jsonEscape(std::string_view s);

    SongManager &manager_;
    TransferConfig config_{};
    int listenFd_ = -1;
#ifdef __SWITCH__
    bool switchNetInit_ = false;
#endif
    std::atomic<bool> running_{false};
    std::atomic<bool> stopReq_{false};
    std::thread worker_;
    mutable std::mutex mu_;
    TransferStatus status_{};
};

} // namespace songs
