#include "update/http_client.hpp"
#include "install/sha256.hpp"
#include "update/version.hpp"
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <curl/curl.h>
#include <fcntl.h>
#include <unistd.h>

#ifdef __SWITCH__
#include <switch.h>
#endif

namespace update {
namespace {

struct NetScope {
    bool active = false;
    bool curlReady = false;
    NetScope() {
#ifdef __SWITCH__
        if (R_SUCCEEDED(socketInitializeDefault())) {
            active = true;
        }
#else
        active = true;
#endif
        if (active && curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK) {
            curlReady = true;
        }
    }
    ~NetScope() {
        if (curlReady) {
            curl_global_cleanup();
        }
#ifdef __SWITCH__
        if (active) {
            socketExit();
        }
#endif
    }
};

HttpError mapCurlError(CURLcode code, const std::atomic<bool>* cancel) {
    if ((cancel && cancel->load()) || code == CURLE_ABORTED_BY_CALLBACK) {
        return HttpError::Cancelled;
    }
    switch (code) {
    case CURLE_OK:
        return HttpError::Ok;
    case CURLE_COULDNT_RESOLVE_HOST:
    case CURLE_COULDNT_RESOLVE_PROXY:
        return HttpError::DnsError;
    case CURLE_OPERATION_TIMEDOUT:
        return HttpError::Timeout;
    case CURLE_SSL_CONNECT_ERROR:
    case CURLE_PEER_FAILED_VERIFICATION:
    case CURLE_SSL_CERTPROBLEM:
    case CURLE_SSL_CIPHER:
    case CURLE_SSL_CACERT_BADFILE:
    case CURLE_SSL_ISSUER_ERROR:
    case CURLE_SSL_PINNEDPUBKEYNOTMATCH:
    case CURLE_SSL_INVALIDCERTSTATUS:
#ifdef CURLE_SSL_CACERT
#if CURLE_SSL_CACERT != CURLE_PEER_FAILED_VERIFICATION
    case CURLE_SSL_CACERT:
#endif
#endif
        return HttpError::TlsError;
    default:
        return HttpError::NetworkError;
    }
}

void applyStrictHttpsOptions(CURL* curl, const CurlHttpConfig& cfg, const std::string& url,
                             char* errbuf) {
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    // HTTPS-only; never allow plaintext HTTP downgrade or redirect to HTTP/FILE.
#if defined(LIBCURL_VERSION_NUM) && LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
#else
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS));
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS));
#endif
    // Permanently enforce strict TLS certificate & hostname verification.
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    if (!cfg.caBundlePath.empty()) {
        curl_easy_setopt(curl, CURLOPT_CAINFO, cfg.caBundlePath.c_str());
    }
    curl_easy_setopt(curl, CURLOPT_PROXY, "");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, cfg.connectTimeoutSec);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "GH3-NS-Launcher/" GH3_LAUNCHER_VERSION);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
}

struct TextCtx {
    std::string* out = nullptr;
    size_t maxBytes = 0;
    const std::atomic<bool>* cancel = nullptr;
    bool tooLarge = false;
};

size_t writeTextCb(void* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* ctx = static_cast<TextCtx*>(userdata);
    if (ctx->cancel && ctx->cancel->load()) return 0;
    size_t n = size * nmemb;
    if (ctx->out->size() + n > ctx->maxBytes) {
        ctx->tooLarge = true;
        return 0;
    }
    ctx->out->append(static_cast<const char*>(ptr), n);
    return n;
}

struct FileCtx {
    int fd = -1;
    uint64_t written = 0;
    uint64_t maxBytes = 0;
    uint64_t totalHint = 0;
    install::Sha256 sha;
    const std::atomic<bool>* cancel = nullptr;
    DownloadProgressFn onProgress;
    bool tooLarge = false;
    bool ioFailed = false;
};

size_t writeFileCb(void* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* ctx = static_cast<FileCtx*>(userdata);
    if (ctx->cancel && ctx->cancel->load()) return 0;
    size_t n = size * nmemb;
    if (ctx->written + n > ctx->maxBytes) {
        ctx->tooLarge = true;
        return 0;
    }
    const uint8_t* p = static_cast<const uint8_t*>(ptr);
    size_t off = 0;
    while (off < n) {
        ssize_t w = ::write(ctx->fd, p + off, n - off);
        if (w < 0) {
            if (errno == EINTR) continue;
            ctx->ioFailed = true;
            return 0;
        }
        if (w == 0) {
            ctx->ioFailed = true;
            return 0;
        }
        off += static_cast<size_t>(w);
    }
    ctx->sha.update(p, n);
    ctx->written += n;
    if (ctx->onProgress) {
        ctx->onProgress(ctx->written, ctx->totalHint);
    }
    return n;
}

struct XferCtx {
    const std::atomic<bool>* cancel = nullptr;
    FileCtx* file = nullptr;
};

int xferInfoCb(void* clientp, curl_off_t dltotal, curl_off_t dlnow, curl_off_t, curl_off_t) {
    auto* ctx = static_cast<XferCtx*>(clientp);
    if (ctx->cancel && ctx->cancel->load()) return 1;
    if (ctx->file && dltotal > 0) {
        ctx->file->totalHint = static_cast<uint64_t>(dltotal);
        if (ctx->file->onProgress) {
            ctx->file->onProgress(ctx->file->written, static_cast<uint64_t>(dltotal));
        }
    }
    (void)dlnow;
    return 0;
}

} // namespace

CurlHttpClient::CurlHttpClient(CurlHttpConfig cfg) : cfg_(std::move(cfg)) {}
CurlHttpClient::~CurlHttpClient() = default;

const char* CurlHttpClient::errorLabel(HttpError err) {
    switch (err) {
    case HttpError::Ok: return "OK";
    case HttpError::InvalidUrl: return "Invalid or non-HTTPS URL";
    case HttpError::DnsError: return "DNS lookup failed";
    case HttpError::TlsError: return "TLS certificate validation failed";
    case HttpError::Timeout: return "Connection timed out";
    case HttpError::NetworkError: return "Network transfer error";
    case HttpError::HttpStatus: return "Server returned HTTP error";
    case HttpError::TooLarge: return "Response exceeded size limit";
    case HttpError::IoError: return "Local storage write error";
    case HttpError::Cancelled: return "Cancelled";
    }
    return "Network error";
}

HttpResponse CurlHttpClient::getText(const std::string& url,
                                     size_t maxBytes,
                                     const std::atomic<bool>* cancel) {
    HttpResponse res{};
    if (!isSafeHttpsUrl(url)) {
        res.error = HttpError::InvalidUrl;
        res.detail = "Only HTTPS URLs are permitted";
        return res;
    }
    if (cancel && cancel->load()) {
        res.error = HttpError::Cancelled;
        return res;
    }

    NetScope scope;
    if (!scope.curlReady) {
        res.error = HttpError::NetworkError;
        res.detail = "Network stack initialization failed";
        return res;
    }

    CURL* curl = curl_easy_init();
    if (!curl) {
        res.error = HttpError::NetworkError;
        res.detail = "Unable to create HTTP handle";
        return res;
    }

    char errbuf[CURL_ERROR_SIZE]{};
    TextCtx tctx{&res.body, maxBytes, cancel, false};
    XferCtx xctx{cancel, nullptr};
    applyStrictHttpsOptions(curl, cfg_, url, errbuf);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, cfg_.requestTimeoutSec);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeTextCb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &tctx);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, xferInfoCb);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &xctx);

    CURLcode rc = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &res.httpStatus);
    curl_easy_cleanup(curl);

    res.bytesReceived = res.body.size();
    res.detail = errbuf;
    if (tctx.tooLarge) {
        res.body.clear();
        res.error = HttpError::TooLarge;
        return res;
    }
    if (rc != CURLE_OK) {
        res.body.clear();
        res.error = mapCurlError(rc, cancel);
        return res;
    }
    if (res.httpStatus < 200 || res.httpStatus >= 300) {
        res.body.clear();
        res.error = HttpError::HttpStatus;
        return res;
    }
    res.error = HttpError::Ok;
    return res;
}

HttpResponse CurlHttpClient::downloadToFile(const std::string& url,
                                            const std::string& destPath,
                                            uint64_t maxBytes,
                                            const std::atomic<bool>* cancel,
                                            DownloadProgressFn onProgress) {
    HttpResponse res{};
    if (!isSafeHttpsUrl(url)) {
        res.error = HttpError::InvalidUrl;
        res.detail = "Only HTTPS URLs are permitted";
        return res;
    }
    if (cancel && cancel->load()) {
        res.error = HttpError::Cancelled;
        return res;
    }

    NetScope scope;
    if (!scope.curlReady) {
        res.error = HttpError::NetworkError;
        res.detail = "Network stack initialization failed";
        return res;
    }

    int fd = ::open(destPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        res.error = HttpError::IoError;
        res.detail = "Unable to open temporary download file";
        return res;
    }

    CURL* curl = curl_easy_init();
    if (!curl) {
        ::close(fd);
        ::unlink(destPath.c_str());
        res.error = HttpError::NetworkError;
        res.detail = "Unable to create HTTP handle";
        return res;
    }

    char errbuf[CURL_ERROR_SIZE]{};
    FileCtx fctx{};
    fctx.fd = fd;
    fctx.maxBytes = maxBytes;
    fctx.cancel = cancel;
    fctx.onProgress = std::move(onProgress);
    XferCtx xctx{cancel, &fctx};

    applyStrictHttpsOptions(curl, cfg_, url, errbuf);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, cfg_.downloadLowSpeedLimit);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, cfg_.downloadLowSpeedTimeSec);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeFileCb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &fctx);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, xferInfoCb);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &xctx);

    CURLcode rc = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &res.httpStatus);
    curl_easy_cleanup(curl);

    bool syncOk = true;
    if (rc == CURLE_OK && !fctx.tooLarge && !fctx.ioFailed) {
        if (::fsync(fd) != 0) syncOk = false;
    }
    if (::close(fd) != 0) syncOk = false;

    res.bytesReceived = fctx.written;
    res.detail = errbuf;

    if (fctx.tooLarge) {
        ::unlink(destPath.c_str());
        res.error = HttpError::TooLarge;
        return res;
    }
    if (fctx.ioFailed || !syncOk) {
        ::unlink(destPath.c_str());
        res.error = HttpError::IoError;
        return res;
    }
    if (rc != CURLE_OK) {
        ::unlink(destPath.c_str());
        res.error = mapCurlError(rc, cancel);
        return res;
    }
    if (res.httpStatus < 200 || res.httpStatus >= 300) {
        ::unlink(destPath.c_str());
        res.error = HttpError::HttpStatus;
        return res;
    }

    res.sha256 = install::Sha256::toHex(fctx.sha.finish());
    res.error = HttpError::Ok;
    return res;
}

} // namespace update
