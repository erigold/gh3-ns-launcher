#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

namespace update {

enum class HttpError {
    Ok,
    InvalidUrl,
    DnsError,
    TlsError,
    Timeout,
    NetworkError,
    HttpStatus,
    TooLarge,
    IoError,
    Cancelled,
};

struct HttpResponse {
    HttpError error = HttpError::Ok;
    long httpStatus = 0;
    uint64_t bytesReceived = 0;
    std::string body;
    std::string sha256;
    std::string detail;
};

using DownloadProgressFn = std::function<void(uint64_t downloaded, uint64_t total)>;

struct HttpClient {
    virtual ~HttpClient() = default;
    virtual HttpResponse getText(const std::string& url,
                                 size_t maxBytes,
                                 const std::atomic<bool>* cancel) = 0;
    virtual HttpResponse downloadToFile(const std::string& url,
                                        const std::string& destPath,
                                        uint64_t maxBytes,
                                        const std::atomic<bool>* cancel,
                                        DownloadProgressFn onProgress) = 0;
};

struct CurlHttpConfig {
    std::string caBundlePath; // Optional PEM CA file for controlled local HTTPS testing
    long connectTimeoutSec = 10;
    long requestTimeoutSec = 30;
    long downloadLowSpeedLimit = 1024;
    long downloadLowSpeedTimeSec = 15;
};

// Strict HTTPS-only libcurl client.
// TLS peer & host verification are permanently enabled and cannot be disabled.
class CurlHttpClient final : public HttpClient {
public:
    explicit CurlHttpClient(CurlHttpConfig cfg = {});
    ~CurlHttpClient() override;

    void setCaBundlePath(const std::string& path) { cfg_.caBundlePath = path; }
    const CurlHttpConfig& config() const { return cfg_; }

    HttpResponse getText(const std::string& url,
                         size_t maxBytes,
                         const std::atomic<bool>* cancel) override;

    HttpResponse downloadToFile(const std::string& url,
                                const std::string& destPath,
                                uint64_t maxBytes,
                                const std::atomic<bool>* cancel,
                                DownloadProgressFn onProgress) override;

    static const char* errorLabel(HttpError err);

private:
    CurlHttpConfig cfg_;
};

} // namespace update
