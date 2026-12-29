#include "songs/transfer_server.hpp"
#include <algorithm>
#include <arpa/inet.h>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <netinet/in.h>
#include <random>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>

#ifdef __SWITCH__
#include <switch.h>
#endif

namespace songs {
namespace {

constexpr size_t kMaxHeaderBytes = 8192;
constexpr size_t kRecvChunkBytes = 16384;
constexpr uint64_t kFreeSpaceMarginBytes = 16ull * 1024ull * 1024ull;

uint64_t steadyMs() {
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

std::string trimAscii(std::string_view sv) {
    size_t a = 0;
    while (a < sv.size() && (sv[a] == ' ' || sv[a] == '\t' || sv[a] == '\r' || sv[a] == '\n')) ++a;
    size_t b = sv.size();
    while (b > a && (sv[b - 1] == ' ' || sv[b - 1] == '\t' || sv[b - 1] == '\r' || sv[b - 1] == '\n')) --b;
    return std::string(sv.substr(a, b - a));
}

bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

bool sendAll(int fd, const char *buf, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = ::send(fd, buf + sent, len - sent, 0);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            return false;
        }
        sent += static_cast<size_t>(n);
    }
    return true;
}

bool parseUint64(std::string_view sv, uint64_t &out) {
    if (sv.empty() || sv.size() > 20) return false;
    uint64_t v = 0;
    for (unsigned char c : sv) {
        if (c < '0' || c > '9') return false;
        uint64_t d = static_cast<uint64_t>(c - '0');
        if (v > (UINT64_MAX - d) / 10ull) return false;
        v = v * 10ull + d;
    }
    out = v;
    return true;
}

} // namespace

const char *TransferServer::uploadPageHtml() {
    return R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>GH3-NS Custom Song Transfer</title>
<style>
body{margin:0;padding:24px;background:#161514;color:#f6ecd7;font-family:system-ui,-apple-system,sans-serif;display:flex;justify-content:center}
.card{max-width:480px;width:100%;background:#211d19;border:2px solid #9d201d;border-radius:10px;padding:24px;box-sizing:border-box}
h1{margin:0 0 6px;font-size:22px;color:#f6ecd7;letter-spacing:.5px}
.sub{margin:0 0 18px;color:#c7b99e;font-size:13px}
label{display:block;font-size:13px;font-weight:600;margin:14px 0 6px;color:#e5d6b7}
input[type=text],input[type=file]{width:100%;box-sizing:border-box;padding:10px;border-radius:6px;border:1px solid #4a4036;background:#141210;color:#f6ecd7;font-size:15px}
button{margin-top:18px;width:100%;padding:12px;border:0;border-radius:6px;background:#9d201d;color:#f6ecd7;font-size:16px;font-weight:700;cursor:pointer}
button:disabled{opacity:.5;cursor:not-allowed}
.bar{margin-top:16px;height:14px;background:#141210;border:1px solid #4a4036;border-radius:7px;overflow:hidden}
.fill{height:100%;width:0%;background:#9d201d;transition:width .1s}
.msg{margin-top:14px;padding:10px 12px;border-radius:6px;font-size:14px;display:none}
.ok{display:block;background:#17351e;border:1px solid #2e8540;color:#d6f5dc}
.err{display:block;background:#3a1414;border:1px solid #b52b27;color:#ffd7d5}
.info{display:block;background:#2c251a;border:1px solid #9c6211;color:#f6e2b3}
</style>
</head>
<body>
<div class="card">
<h1>GH3-NS Song Transfer</h1>
<p class="sub">Upload a converted GH3 custom song package (.zip) to Nintendo Switch.</p>
<label for="code">6-Digit Session Code (shown on Switch)</label>
<input id="code" type="text" maxlength="12" inputmode="numeric" placeholder="e.g. 482913" autocomplete="off">
<label for="file">Converted Song Package (.zip)</label>
<input id="file" type="file" accept=".zip,application/zip">
<button id="btn" type="button">Upload Song</button>
<div class="bar"><div id="fill" class="fill"></div></div>
<div id="msg" class="msg"></div>
</div>
<script>
const btn=document.getElementById('btn'),code=document.getElementById('code'),
file=document.getElementById('file'),fill=document.getElementById('fill'),msg=document.getElementById('msg');
function show(cls,t){msg.className='msg '+cls;msg.textContent=t;}
btn.onclick=()=>{
  const c=code.value.trim(),f=file.files&&file.files[0];
  if(!c){show('err','Enter the 6-digit session code shown on your Switch.');return;}
  if(!f){show('err','Select a converted .zip song package first.');return;}
  btn.disabled=true;fill.style.width='0%';show('info','Uploading '+f.name+'...');
  const x=new XMLHttpRequest();
  x.open('POST','/upload',true);
  x.setRequestHeader('X-Session-Code',c);
  x.setRequestHeader('Content-Type','application/zip');
  x.upload.onprogress=(e)=>{
    if(e.lengthComputable&&e.total>0){
      const p=Math.round((e.loaded*100)/e.total);
      fill.style.width=p+'%';
      show('info','Uploading '+p+'% ('+(e.loaded/1048576).toFixed(2)+' / '+(e.total/1048576).toFixed(2)+' MiB)...');
    }
  };
  x.onload=()=>{
    btn.disabled=false;
    try{
      const r=JSON.parse(x.responseText||'{}');
      if(x.status===200&&r.ok){
        fill.style.width='100%';
        show('ok','Installed: '+(r.title||'Song')+' - '+(r.artist||'Unknown Artist'));
        file.value='';
      }else{
        show('err','Error ('+x.status+'): '+(r.error||'Transfer rejected'));
      }
    }catch(_){show('err','Unexpected server response ('+x.status+')');}
  };
  x.onerror=()=>{btn.disabled=false;show('err','Network error or transfer interrupted.');};
  x.send(f);
};
</script>
</body>
</html>
)HTML";
}

TransferServer::TransferServer(SongManager &manager) : manager_(manager) {}

TransferServer::~TransferServer() { stop(); }

std::string TransferServer::generateSessionCode() {
    uint32_t seed = 0;
#ifdef __SWITCH__
    if (R_FAILED(csrngGetRandomBytes(&seed, sizeof(seed)))) {
        seed = static_cast<uint32_t>(armGetSystemTick() ^ (armGetSystemTick() >> 32));
    }
#else
    std::random_device rd;
    seed = rd();
#endif
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> dist(100000, 999999);
    return std::to_string(dist(rng));
}

std::string TransferServer::jsonEscape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') {
            out.push_back('\\');
            out.push_back(static_cast<char>(c));
        } else if (c >= 0x20u && c != 0x7Fu) {
            out.push_back(static_cast<char>(c));
        }
    }
    return out;
}

TransferStatus TransferServer::status() const {
    std::lock_guard<std::mutex> lock(mu_);
    return status_;
}

bool TransferServer::start(const TransferConfig &cfg) {
    if (running_.load(std::memory_order_acquire)) return true;
    stop();
    config_ = cfg;
    stopReq_.store(false, std::memory_order_release);

    std::string localIp = "127.0.0.1";
#ifdef __SWITCH__
    if (R_FAILED(socketInitializeDefault())) {
        std::lock_guard<std::mutex> lock(mu_);
        status_ = {};
        status_.phase = TransferPhase::Failed;
        status_.lastWasError = true;
        status_.lastMessage = "Network socket initialization failed";
        return false;
    }
    switchNetInit_ = true;
    if (R_SUCCEEDED(nifmInitialize(NifmServiceType_User))) {
        u32 ip = 0;
        Result rc = nifmGetCurrentIpAddress(&ip);
        nifmExit();
        if (R_SUCCEEDED(rc) && ip != 0) {
            char buf[32];
            std::snprintf(buf, sizeof buf, "%u.%u.%u.%u",
                          ip & 0xFFu, (ip >> 8) & 0xFFu, (ip >> 16) & 0xFFu, (ip >> 24) & 0xFFu);
            localIp = buf;
        } else {
            socketExit();
            switchNetInit_ = false;
            std::lock_guard<std::mutex> lock(mu_);
            status_ = {};
            status_.phase = TransferPhase::Failed;
            status_.lastWasError = true;
            status_.lastMessage = "No active Wi-Fi connection detected";
            return false;
        }
    }
#endif

    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
#ifdef __SWITCH__
        if (switchNetInit_) {
            socketExit();
            switchNetInit_ = false;
        }
#endif
        std::lock_guard<std::mutex> lock(mu_);
        status_ = {};
        status_.phase = TransferPhase::Failed;
        status_.lastWasError = true;
        status_.lastMessage = "Cannot open listening socket";
        return false;
    }

    int yes = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    bool bound = false;
    uint16_t boundPort = 0;
    const int attempts = (cfg.preferredPort == 0) ? 1 : 9;
    for (int i = 0; i < attempts; ++i) {
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr =
            cfg.bindLoopbackOnly ? htonl(0x7F000001u) : htonl(INADDR_ANY);
        uint16_t tryPort = (cfg.preferredPort == 0) ? 0 : static_cast<uint16_t>(cfg.preferredPort + i);
        addr.sin_port = htons(tryPort);
        if (::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0) {
            sockaddr_in actual{};
            socklen_t alen = sizeof(actual);
            if (::getsockname(fd, reinterpret_cast<sockaddr *>(&actual), &alen) == 0) {
                boundPort = ntohs(actual.sin_port);
            } else {
                boundPort = tryPort;
            }
            bound = true;
            break;
        }
    }
    if (!bound || ::listen(fd, 4) != 0) {
        ::close(fd);
#ifdef __SWITCH__
        if (switchNetInit_) {
            socketExit();
            switchNetInit_ = false;
        }
#endif
        std::lock_guard<std::mutex> lock(mu_);
        status_ = {};
        status_.phase = TransferPhase::Failed;
        status_.lastWasError = true;
        status_.lastMessage = "Failed to bind local HTTP port";
        return false;
    }

    listenFd_ = fd;
    std::string code = cfg.fixedSessionCode.empty() ? generateSessionCode() : cfg.fixedSessionCode;

    {
        std::lock_guard<std::mutex> lock(mu_);
        status_ = {};
        status_.running = true;
        status_.phase = TransferPhase::Waiting;
        status_.ipAddress = localIp;
        status_.port = boundPort;
        status_.sessionCode = code;
        status_.lastMessage = "Open URL in your browser and upload a converted .zip";
        status_.lastWasError = false;
    }

    running_.store(true, std::memory_order_release);
    worker_ = std::thread(&TransferServer::workerLoop, this);
    return true;
}

void TransferServer::stop() {
    stopReq_.store(true, std::memory_order_release);
    if (worker_.joinable()) {
        worker_.join();
    }
    if (listenFd_ >= 0) {
        ::close(listenFd_);
        listenFd_ = -1;
    }
    manager_.cleanupTempDir();
#ifdef __SWITCH__
    if (switchNetInit_) {
        socketExit();
        switchNetInit_ = false;
    }
#endif
    running_.store(false, std::memory_order_release);
    std::lock_guard<std::mutex> lock(mu_);
    status_.running = false;
    status_.phase = TransferPhase::Stopped;
}

void TransferServer::sendHttpResponse(int fd, int code, const char *statusText,
                                      const char *contentType, std::string_view body) {
    char hdr[512];
    int n = std::snprintf(
        hdr, sizeof hdr,
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n"
        "Cache-Control: no-store\r\n"
        "X-Content-Type-Options: nosniff\r\n"
        "\r\n",
        code, statusText, contentType, body.size());
    if (n > 0) {
        sendAll(fd, hdr, static_cast<size_t>(n));
        if (!body.empty()) sendAll(fd, body.data(), body.size());
    }
}

void TransferServer::workerLoop() {
    while (!stopReq_.load(std::memory_order_acquire)) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(listenFd_, &rfds);
        timeval tv{};
        tv.tv_sec = 0;
        tv.tv_usec = 100000; // 100 ms responsiveness for instant shutdown
        int r = ::select(listenFd_ + 1, &rfds, nullptr, nullptr, &tv);
        if (r <= 0) continue;
        if (!FD_ISSET(listenFd_, &rfds)) continue;

        sockaddr_in peer{};
        socklen_t plen = sizeof(peer);
        int cfd = ::accept(listenFd_, reinterpret_cast<sockaddr *>(&peer), &plen);
        if (cfd < 0) continue;

        timeval rtv{};
        rtv.tv_sec = 5;
        rtv.tv_usec = 0;
        ::setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &rtv, sizeof(rtv));
        ::setsockopt(cfd, SOL_SOCKET, SO_SNDTIMEO, &rtv, sizeof(rtv));

        handleClient(cfd);
        ::close(cfd);
    }
}

void TransferServer::handleClient(int fd) {
    // 1. Read HTTP request headers up to \r\n\r\n
    std::string req;
    req.reserve(1024);
    size_t hdrEnd = std::string::npos;
    char tmp[1024];
    while (req.size() < kMaxHeaderBytes && !stopReq_.load(std::memory_order_acquire)) {
        ssize_t n = ::recv(fd, tmp, sizeof(tmp), 0);
        if (n <= 0) return;
        req.append(tmp, static_cast<size_t>(n));
        hdrEnd = req.find("\r\n\r\n");
        if (hdrEnd != std::string::npos) break;
    }
    if (hdrEnd == std::string::npos) {
        sendHttpResponse(fd, 400, "Bad Request", "application/json",
                         R"({"ok":false,"error":"Malformed HTTP request"})");
        return;
    }

    std::string_view headerBlock(req.data(), hdrEnd);
    size_t lineEnd = headerBlock.find("\r\n");
    std::string_view reqLine =
        (lineEnd == std::string_view::npos) ? headerBlock : headerBlock.substr(0, lineEnd);

    // Parse "METHOD PATH HTTP/1.x"
    size_t sp1 = reqLine.find(' ');
    size_t sp2 = (sp1 == std::string_view::npos) ? std::string_view::npos : reqLine.find(' ', sp1 + 1);
    if (sp1 == std::string_view::npos || sp2 == std::string_view::npos) {
        sendHttpResponse(fd, 400, "Bad Request", "application/json",
                         R"({"ok":false,"error":"Invalid request line"})");
        return;
    }
    std::string_view method = reqLine.substr(0, sp1);
    std::string_view path = reqLine.substr(sp1 + 1, sp2 - sp1 - 1);

    // Parse headers of interest
    uint64_t contentLength = 0;
    bool hasContentLength = false;
    std::string headerCode;
    bool expectContinue = false;
    if (lineEnd != std::string_view::npos) {
        size_t pos = lineEnd + 2;
        while (pos < headerBlock.size()) {
            size_t next = headerBlock.find("\r\n", pos);
            std::string_view line = (next == std::string_view::npos)
                                        ? headerBlock.substr(pos)
                                        : headerBlock.substr(pos, next - pos);
            size_t colon = line.find(':');
            if (colon != std::string_view::npos) {
                std::string k = trimAscii(line.substr(0, colon));
                std::string v = trimAscii(line.substr(colon + 1));
                if (iequals(k, "Content-Length")) {
                    hasContentLength = parseUint64(v, contentLength);
                } else if (iequals(k, "X-Session-Code")) {
                    headerCode = v;
                } else if (iequals(k, "Expect") && iequals(v, "100-continue")) {
                    expectContinue = true;
                }
            }
            if (next == std::string_view::npos) break;
            pos = next + 2;
        }
    }

    // Strict endpoint allowlist: ONLY GET / and POST /upload
    if (method == "GET" && (path == "/" || path == "/index.html")) {
        const char *html = uploadPageHtml();
        sendHttpResponse(fd, 200, "OK", "text/html; charset=utf-8",
                         std::string_view(html, std::strlen(html)));
        return;
    }
    if (path != "/upload") {
        sendHttpResponse(fd, 404, "Not Found", "application/json",
                         R"({"ok":false,"error":"Endpoint not found"})");
        return;
    }
    if (method != "POST") {
        sendHttpResponse(fd, 405, "Method Not Allowed", "application/json",
                         R"({"ok":false,"error":"Only POST /upload is allowed"})");
        return;
    }

    // Verify 6-digit session code BEFORE touching storage (constant-time compare)
    std::string expectedCode;
    {
        std::lock_guard<std::mutex> lock(mu_);
        expectedCode = status_.sessionCode;
    }
    bool codeMatch = !headerCode.empty() && headerCode.size() == expectedCode.size();
    if (codeMatch) {
        unsigned char diff = 0;
        for (size_t i = 0; i < expectedCode.size(); ++i) {
            diff |= static_cast<unsigned char>(headerCode[i] ^ expectedCode[i]);
        }
        codeMatch = (diff == 0);
    }
    if (!codeMatch) {
        sendHttpResponse(fd, 403, "Forbidden", "application/json",
                         R"({"ok":false,"error":"Invalid or missing session code"})");
        return;
    }

    if (!hasContentLength || contentLength < 22) {
        sendHttpResponse(fd, 400, "Bad Request", "application/json",
                         R"({"ok":false,"error":"Missing or invalid Content-Length"})");
        return;
    }
    if (contentLength > config_.zipLimits.maxArchiveBytes) {
        sendHttpResponse(fd, 413, "Payload Too Large", "application/json",
                         R"({"ok":false,"error":"ZIP archive exceeds maximum size limit"})");
        return;
    }

    // Prepare temp directory outside 00000002/
    std::string tmpRoot;
    if (!manager_.resolveTempRoot(tmpRoot)) {
        sendHttpResponse(fd, 500, "Internal Server Error", "application/json",
                         R"({"ok":false,"error":"Invalid installation path"})");
        return;
    }
    // Check free space BEFORE receiving full payload
    {
        PosixSongFs checkFs;
        uint64_t freeBytes = 0;
        if (checkFs.freeSpace(manager_.userRoot(), freeBytes) == install::FsError::Ok) {
            if (freeBytes < contentLength * 2ull + kFreeSpaceMarginBytes) {
                sendHttpResponse(fd, 507, "Insufficient Storage", "application/json",
                                 R"({"ok":false,"error":"Insufficient free SD card space"})");
                return;
            }
        }
        checkFs.makeDir(manager_.userRoot());
        checkFs.makeDir(tmpRoot);
    }

    std::string zipTmpPath;
    if (!install::joinUnderRoot(tmpRoot, "incoming_song.zip", zipTmpPath)) {
        sendHttpResponse(fd, 500, "Internal Server Error", "application/json",
                         R"({"ok":false,"error":"Invalid temporary file path"})");
        return;
    }
    std::remove(zipTmpPath.c_str());

    if (expectContinue) {
        const char cont[] = "HTTP/1.1 100 Continue\r\n\r\n";
        sendAll(fd, cont, sizeof(cont) - 1);
    }

    FILE *out = std::fopen(zipTmpPath.c_str(), "wb");
    if (!out) {
        sendHttpResponse(fd, 500, "Internal Server Error", "application/json",
                         R"({"ok":false,"error":"Cannot open temporary file for writing"})");
        return;
    }

    const uint64_t tTransferStart = steadyMs();
    {
        std::lock_guard<std::mutex> lock(mu_);
        status_.phase = TransferPhase::Receiving;
        status_.bytesReceived = 0;
        status_.bytesTotal = contentLength;
        status_.lastMessage = "Receiving song package...";
        status_.lastWasError = false;
    }

    // Write any body bytes already read alongside headers
    uint64_t received = 0;
    bool writeOk = true;
    size_t bodyStart = hdrEnd + 4;
    if (bodyStart < req.size()) {
        size_t avail = std::min<size_t>(req.size() - bodyStart,
                                        static_cast<size_t>(std::min<uint64_t>(contentLength, SIZE_MAX)));
        if (avail > 0) {
            if (std::fwrite(req.data() + bodyStart, 1, avail, out) != avail) {
                writeOk = false;
            } else {
                received += avail;
            }
        }
    }

    std::vector<char> buf(kRecvChunkBytes);
    int idleTicks = 0;
    while (writeOk && received < contentLength && !stopReq_.load(std::memory_order_acquire)) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(fd, &rfds);
        timeval tv{};
        tv.tv_sec = 0;
        tv.tv_usec = 200000;
        int sr = ::select(fd + 1, &rfds, nullptr, nullptr, &tv);
        if (sr < 0) {
            if (errno == EINTR) continue;
            writeOk = false;
            break;
        }
        if (sr == 0) {
            if (++idleTicks > 75) { // 15 s stall timeout
                writeOk = false;
                break;
            }
            continue;
        }
        idleTicks = 0;
        size_t want = static_cast<size_t>(std::min<uint64_t>(contentLength - received, buf.size()));
        ssize_t n = ::recv(fd, buf.data(), want, 0);
        if (n <= 0) {
            writeOk = false;
            break;
        }
        if (std::fwrite(buf.data(), 1, static_cast<size_t>(n), out) != static_cast<size_t>(n)) {
            writeOk = false;
            break;
        }
        received += static_cast<uint64_t>(n);
        std::lock_guard<std::mutex> lock(mu_);
        status_.bytesReceived = received;
    }

    if (std::fflush(out) != 0) writeOk = false;
    std::fclose(out);

    const uint64_t transferMs = steadyMs() - tTransferStart;

    if (!writeOk || received != contentLength || stopReq_.load(std::memory_order_acquire)) {
        std::remove(zipTmpPath.c_str());
        {
            std::lock_guard<std::mutex> lock(mu_);
            status_.phase = TransferPhase::Failed;
            status_.lastTransferMs = transferMs;
            status_.lastWasError = true;
            status_.lastMessage = "Transfer interrupted; temporary file cleaned up";
        }
        sendHttpResponse(fd, 400, "Bad Request", "application/json",
                         R"({"ok":false,"error":"Transfer interrupted before completion"})");
        return;
    }

    // Validate & install atomically from temp location into 00000002/
    {
        std::lock_guard<std::mutex> lock(mu_);
        status_.phase = TransferPhase::Validating;
        status_.bytesReceived = contentLength;
        status_.lastTransferMs = transferMs;
        status_.lastMessage = "Validating and installing package...";
    }

    const uint64_t tValStart = steadyMs();
    auto installRes = manager_.validateAndInstallZip(zipTmpPath, config_.zipLimits);
    const uint64_t validateMs = steadyMs() - tValStart;
    std::remove(zipTmpPath.c_str());

    if (installRes.error == SongError::Ok) {
        {
            std::lock_guard<std::mutex> lock(mu_);
            status_.phase = TransferPhase::Installed;
            status_.lastValidateMs = validateMs;
            status_.installedCount += 1;
            status_.lastTitle = installRes.installed.title;
            status_.lastArtist = installRes.installed.artist;
            status_.lastWasError = false;
            status_.lastMessage = "Installed: " + installRes.installed.title;
        }
        std::string body = std::string(R"({"ok":true,"title":")") +
                           jsonEscape(installRes.installed.title) + R"(","artist":")" +
                           jsonEscape(installRes.installed.artist) + R"(","dir":")" +
                           jsonEscape(installRes.installed.dirName) + R"("})";
        sendHttpResponse(fd, 200, "OK", "application/json", body);
    } else {
        int httpCode = 400;
        const char *httpText = "Bad Request";
        if (installRes.error == SongError::DuplicatePackage ||
            installRes.error == SongError::DuplicateSongId) {
            httpCode = 409;
            httpText = "Conflict";
        } else if (installRes.error == SongError::InsufficientSpace) {
            httpCode = 507;
            httpText = "Insufficient Storage";
        } else if (installRes.error == SongError::SizeLimitExceeded) {
            httpCode = 413;
            httpText = "Payload Too Large";
        }
        std::string msg = installRes.detail.empty() ? SongManager::errorLabel(installRes.error)
                                                    : installRes.detail;
        {
            std::lock_guard<std::mutex> lock(mu_);
            status_.phase = TransferPhase::Failed;
            status_.lastValidateMs = validateMs;
            status_.lastWasError = true;
            status_.lastMessage = msg;
        }
        std::string body = std::string(R"({"ok":false,"error":")") + jsonEscape(msg) + R"("})";
        sendHttpResponse(fd, httpCode, httpText, "application/json", body);
    }
}

} // namespace songs
