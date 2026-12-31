#include "install/sha256.hpp"
#include "update/http_client.hpp"
#include "update/manager.hpp"
#include "update/worker.hpp"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <map>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {

void check(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        std::abort();
    }
}

void writeLe32(std::vector<uint8_t>& buf, size_t off, uint32_t v) {
    buf[off + 0] = static_cast<uint8_t>(v & 0xFFu);
    buf[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    buf[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    buf[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

void writeLe64(std::vector<uint8_t>& buf, size_t off, uint64_t v) {
    writeLe32(buf, off, static_cast<uint32_t>(v & 0xFFFFFFFFu));
    writeLe32(buf, off + 4, static_cast<uint32_t>((v >> 32) & 0xFFFFFFFFu));
}

// Build a structurally valid synthetic NRO0 + ASET + NACP binary.
std::vector<uint8_t> buildSyntheticNro(const std::string& nacpName,
                                       const std::string& nacpVersion,
                                       uint8_t fillSeed) {
    constexpr uint32_t kNroSize = 0x4000u;     // 16 KiB code/ro/data
    constexpr uint32_t kAssetHdrSize = 0x40u;  // ASET header
    constexpr uint32_t kNacpSize = 0x4000u;    // 16 KiB NACP
    std::vector<uint8_t> buf(kNroSize + kAssetHdrSize + kNacpSize, fillSeed);

    std::memcpy(buf.data() + 16, "NRO0", 4);
    writeLe32(buf, 20, 0);        // version = 0
    writeLe32(buf, 24, kNroSize); // nro size
    // .text: off=0x0, size=0x1000
    writeLe32(buf, 32, 0x0u);
    writeLe32(buf, 36, 0x1000u);
    // .ro: off=0x1000, size=0x1000
    writeLe32(buf, 40, 0x1000u);
    writeLe32(buf, 44, 0x1000u);
    // .data: off=0x2000, size=0x2000
    writeLe32(buf, 48, 0x2000u);
    writeLe32(buf, 52, 0x2000u);

    // ASET at offset kNroSize
    std::memcpy(buf.data() + kNroSize, "ASET", 4);
    writeLe32(buf, kNroSize + 4, 0u);          // version 0
    writeLe64(buf, kNroSize + 8, 0u);          // icon offset
    writeLe64(buf, kNroSize + 16, 0u);         // icon size
    writeLe64(buf, kNroSize + 24, kAssetHdrSize); // nacp offset relative to ASET
    writeLe64(buf, kNroSize + 32, kNacpSize);  // nacp size
    writeLe64(buf, kNroSize + 40, 0u);         // romfs offset
    writeLe64(buf, kNroSize + 48, 0u);         // romfs size

    // NACP: title[0].name at +0 (512 bytes), display_version at +0x3060 (16 bytes)
    size_t nacpOff = kNroSize + kAssetHdrSize;
    std::memset(buf.data() + nacpOff, 0, kNacpSize);
    std::memcpy(buf.data() + nacpOff, nacpName.data(), std::min<size_t>(nacpName.size(), 511));
    std::memcpy(buf.data() + nacpOff + 0x3060u, nacpVersion.data(),
                std::min<size_t>(nacpVersion.size(), 15));
    return buf;
}

std::string sha256Of(const std::vector<uint8_t>& b) {
    install::Sha256 s;
    s.update(b.data(), b.size());
    return install::Sha256::toHex(s.finish());
}

void writeFileRaw(const std::string& path, const std::vector<uint8_t>& data) {
    int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    check(fd >= 0, "open test file");
    size_t off = 0;
    while (off < data.size()) {
        ssize_t n = ::write(fd, data.data() + off, data.size() - off);
        check(n > 0, "write test file");
        off += static_cast<size_t>(n);
    }
    ::close(fd);
}

std::vector<uint8_t> readFileRaw(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    check(f != nullptr, "read test file");
    std::fseek(f, 0, SEEK_END);
    long sz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    std::vector<uint8_t> out(static_cast<size_t>(sz));
    if (sz > 0) check(std::fread(out.data(), 1, out.size(), f) == out.size(), "fread");
    std::fclose(f);
    return out;
}

struct MockHttp final : update::HttpClient {
    std::map<std::string, update::HttpResponse> textMap;
    std::map<std::string, std::vector<uint8_t>> binMap;
    update::HttpError downloadError = update::HttpError::Ok;
    bool cancelMidDownload = false;
    bool truncateHalf = false;
    std::atomic<bool>* cancelToTrip = nullptr;

    update::HttpResponse getText(const std::string& url,
                                 size_t,
                                 const std::atomic<bool>* cancel) override {
        if (cancel && cancel->load()) {
            return {update::HttpError::Cancelled, 0, 0, "", "", "cancelled"};
        }
        auto it = textMap.find(url);
        if (it == textMap.end()) {
            return {update::HttpError::HttpStatus, 404, 0, "", "", "404"};
        }
        return it->second;
    }

    update::HttpResponse downloadToFile(const std::string& url,
                                        const std::string& destPath,
                                        uint64_t maxBytes,
                                        const std::atomic<bool>* cancel,
                                        update::DownloadProgressFn onProgress) override {
        update::HttpResponse r{};
        if (downloadError != update::HttpError::Ok) {
            r.error = downloadError;
            return r;
        }
        auto it = binMap.find(url);
        if (it == binMap.end()) {
            r.error = update::HttpError::HttpStatus;
            r.httpStatus = 404;
            return r;
        }
        const auto& bytes = it->second;
        if (bytes.size() > maxBytes) {
            r.error = update::HttpError::TooLarge;
            return r;
        }
        size_t toWrite = truncateHalf ? (bytes.size() / 2) : bytes.size();
        int fd = ::open(destPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0) {
            r.error = update::HttpError::IoError;
            return r;
        }
        install::Sha256 sha;
        size_t off = 0;
        constexpr size_t kChunk = 4096;
        while (off < toWrite) {
            if (cancelMidDownload && off >= kChunk && cancelToTrip) {
                cancelToTrip->store(true);
            }
            if (cancel && cancel->load()) {
                ::close(fd);
                ::unlink(destPath.c_str());
                r.error = update::HttpError::Cancelled;
                return r;
            }
            size_t n = std::min(kChunk, toWrite - off);
            ssize_t w = ::write(fd, bytes.data() + off, n);
            if (w <= 0) {
                ::close(fd);
                ::unlink(destPath.c_str());
                r.error = update::HttpError::IoError;
                return r;
            }
            sha.update(bytes.data() + off, static_cast<size_t>(w));
            off += static_cast<size_t>(w);
            if (onProgress) onProgress(off, bytes.size());
        }
        ::fsync(fd);
        ::close(fd);
        if (truncateHalf) {
            r.error = update::HttpError::NetworkError;
            r.bytesReceived = off;
            ::unlink(destPath.c_str());
            return r;
        }
        r.error = update::HttpError::Ok;
        r.httpStatus = 200;
        r.bytesReceived = off;
        r.sha256 = install::Sha256::toHex(sha.finish());
        return r;
    }
};

struct FaultUpdateFs final : update::UpdateFs {
    update::PosixUpdateFs inner;
    bool forceLowSpace = false;
    bool failRenameToSelf = false;
    bool failBackupCopy = false;
    bool corruptPostInstallHash = false;
    mutable int hashSelfCount = 0;
    std::string selfPathWatch;

    bool exists(const std::string& p) const override { return inner.exists(p); }
    install::FsError fileSize(const std::string& p, uint64_t& sz) const override {
        return inner.fileSize(p, sz);
    }
    install::FsError freeSpace(const std::string& dir, uint64_t& out) const override {
        if (forceLowSpace) {
            out = 1024;
            return install::FsError::Ok;
        }
        return inner.freeSpace(dir, out);
    }
    install::FsError readSmallText(const std::string& p, std::string& out) const override {
        return inner.readSmallText(p, out);
    }
    install::FsError writeSmallTextAndSync(const std::string& p,
                                           const std::string& t) const override {
        return inner.writeSmallTextAndSync(p, t);
    }
    install::FsError copyFileAndSync(const std::string& src,
                                     const std::string& dst) const override {
        if (failBackupCopy && dst.find("backup.nro.tmp") != std::string::npos) {
            return install::FsError::IoError;
        }
        return inner.copyFileAndSync(src, dst);
    }
    install::FsError renameFile(const std::string& from, const std::string& to) const override {
        if (failRenameToSelf && to == selfPathWatch) {
            return install::FsError::IoError;
        }
        return inner.renameFile(from, to);
    }
    install::FsError removeFile(const std::string& p) const override {
        return inner.removeFile(p);
    }
    install::FsError hashFileSha256(const std::string& p,
                                    std::string& outHex,
                                    uint64_t& outBytes,
                                    const std::atomic<bool>* cancel) const override {
        auto err = inner.hashFileSha256(p, outHex, outBytes, cancel);
        if (err == install::FsError::Ok && corruptPostInstallHash && p == selfPathWatch) {
            ++hashSelfCount;
            if (hashSelfCount == 2) {
                outHex = std::string(64, '0');
            }
        }
        return err;
    }
    bool validateNroIdentity(const std::string& p,
                             uint64_t sz,
                             std::string& name,
                             std::string& ver) const override {
        return inner.validateNroIdentity(p, sz, name, ver);
    }
};

std::string makeGh3ManifestJson(bool pubAuth = false) {
    return std::string(R"JSON({
  "schema": 1,
  "manifest_version": "2026.12.21.2",
  "distribution": {
    "status": "stable",
    "public_binaries_authorized": )JSON") +
           (pubAuth ? "true" : "false") +
           R"JSON(,
    "note": "Private build containing recompiled game code."
  },
  "builds": [
    {
      "id": "0.5.0-69d4437",
      "files": {
        "nro": {
          "file": "builds/gh3-nx-0.5.0-69d4437.nro",
          "sha256": "cdc70107d79b70643365ddf0d8527a2b7cbca4c5e99371ada88fcbad76d976d7",
          "size": 65734710
        }
      },
      "updates_installations": [
        "cdc70107d79b70643365ddf0d8527a2b7cbca4c5e99371ada88fcbad76d976d7",
        "2eefc6099493c88182e77ff4fb2f1a5a4a2582f592d14b6420600233da521c4a"
      ]
    }
  ],
  "known_installations": {
    "cdc70107d79b70643365ddf0d8527a2b7cbca4c5e99371ada88fcbad76d976d7": "0.5.0-69d4437, Joy-Con motion opt-in (2026.12.21.1)"
  },
  "default_build": { "x360-multi5": "0.5.0-69d4437" }
})JSON";
}

std::string makeLauncherManifestJson(const std::string& ver,
                                     const std::string& url,
                                     uint64_t size,
                                     const std::string& sha,
                                     const std::string& product = "GH3-NS Launcher",
                                     const std::string& minLauncher = "",
                                     const std::string& minHos = "") {
    std::string j = "{\"schema\":1,\"product\":\"" + product + "\",\"version\":\"" + ver +
                    "\",\"url\":\"" + url + "\",\"size\":" + std::to_string(size) +
                    ",\"sha256\":\"" + sha + "\",\"notes\":\"Phase 6 release\"";
    if (!minLauncher.empty()) j += ",\"min_launcher_version\":\"" + minLauncher + "\"";
    if (!minHos.empty()) j += ",\"min_hos_version\":\"" + minHos + "\"";
    j += "}";
    return j;
}

} // namespace

int main() {
    char dirTmpl[] = "/tmp/gh3ns_p6_test_XXXXXX";
    char* tmpDirC = ::mkdtemp(dirTmpl);
    check(tmpDirC != nullptr, "mkdtemp");
    std::string tmpDir(tmpDirC);

    const std::string selfPath = tmpDir + "/gh3-ns-launcher.nro";
    const std::string unrelatedPath = tmpDir + "/unrelated.txt";
    const std::vector<uint8_t> unrelatedBytes = {'k', 'e', 'e', 'p', '_', 'm', 'e', '\n'};
    writeFileRaw(unrelatedPath, unrelatedBytes);

    const auto v040 = buildSyntheticNro("GH3-NS Launcher", "0.4.0", 0x11);
    const auto v050 = buildSyntheticNro("GH3-NS Launcher", "0.5.0", 0x22);
    const auto wrongProd = buildSyntheticNro("GH3-NX", "0.5.0", 0x33);
    const auto wrongVer = buildSyntheticNro("GH3-NS Launcher", "0.9.9", 0x44);
    const std::vector<uint8_t> corruptNro(8192, 0xAA);

    const std::string sha040 = sha256Of(v040);
    const std::string sha050 = sha256Of(v050);
    const std::string shaWrongProd = sha256Of(wrongProd);
    const std::string shaWrongVer = sha256Of(wrongVer);
    const std::string shaCorrupt = sha256Of(corruptNro);
    writeFileRaw(selfPath, v040);

    const std::string gh3Url = "https://example.invalid/manifest.json";
    const std::string lnUrl = "https://example.invalid/launcher.json";
    const std::string nroUrl = "https://example.invalid/launcher-0.5.0.nro";

    // 1. Version parsing & HTTPS URL guard
    {
        update::SemVer a, b;
        check(update::parseSemVer("0.4.0", a) && update::parseSemVer("0.5.0", b), "parseSemVer");
        check(update::compareSemVer(a, b) < 0 && update::compareSemVer(b, a) > 0, "compareSemVer");
        check(!update::isSafeHttpsUrl("http://example.com/a.nro"), "reject http");
        check(!update::isSafeHttpsUrl("file:///etc/passwd"), "reject file");
        check(update::isSafeHttpsUrl("https://erigold.github.io/gh3-ns-installer/release/manifest.json"),
              "accept https");
    }

    // 2. Real CurlHttpClient rejects plaintext HTTP and unreachable DNS cleanly
    {
        update::CurlHttpClient realHttp;
        auto badScheme = realHttp.getText("http://127.0.0.1:1/test", 4096, nullptr);
        check(badScheme.error == update::HttpError::InvalidUrl, "curl rejects http");
    }

    // 3. Up-to-date check (both GH3 and Launcher)
    {
        MockHttp http;
        FaultUpdateFs fs;
        http.textMap[gh3Url] = {update::HttpError::Ok, 200, 0, makeGh3ManifestJson(false), "", ""};
        http.textMap[lnUrl] = {update::HttpError::Ok, 200, 0,
                               makeLauncherManifestJson("0.4.0", nroUrl, v040.size(), sha040), "", ""};
        update::UpdateManager mgr(http, fs);
        update::UpdateConfig cfg;
        cfg.gh3ManifestUrl = gh3Url;
        cfg.launcherManifestUrl = lnUrl;
        cfg.installedLauncherVersion = "0.4.0";
        cfg.selfNroPath = selfPath;
        mgr.setConfig(cfg);

        install::InstallationReport ir{};
        ir.nroExists = true;
        ir.executablePath = tmpDir + "/gh3.nro";
        ir.nroStructValid = true;
        ir.nroNacpVersion = "0.5.0-builder";

        auto rep = mgr.checkForUpdates(&ir);
        check(rep.gh3.status == update::UpdateStatus::UpToDate &&
                  rep.gh3.installedVersion == "0.5.0", "local build matches the published release version");
        check(!rep.gh3.directInstallSupported && rep.gh3.requiresInstaller, "gh3 installer only");
        check(rep.launcher.status == update::UpdateStatus::UpToDate, "launcher up to date");
        check(!rep.launcher.directInstallSupported, "no install when up to date");
    }

    // 4. GH3 older build -> UpdateAvailable (blocked auto-install), Unknown GH3 -> UnknownInstalledVersion
    {
        MockHttp http;
        FaultUpdateFs fs;
        http.textMap[gh3Url] = {update::HttpError::Ok, 200, 0, makeGh3ManifestJson(false), "", ""};
        http.textMap[lnUrl] = {update::HttpError::Ok, 200, 0,
                               makeLauncherManifestJson("0.3.0", nroUrl, v040.size(), sha040), "", ""};
        update::UpdateManager mgr(http, fs);
        update::UpdateConfig cfg;
        cfg.gh3ManifestUrl = gh3Url;
        cfg.launcherManifestUrl = lnUrl;
        cfg.installedLauncherVersion = "0.4.0";
        cfg.selfNroPath = selfPath;
        mgr.setConfig(cfg);

        install::InstallationReport ir{};
        ir.nroExists = true;
        ir.executablePath = tmpDir + "/gh3.nro";
        ir.nroStructValid = true;
        ir.nroNacpVersion = "0.4.0-local";

        auto rep = mgr.checkForUpdates(&ir);
        check(rep.gh3.status == update::UpdateStatus::UpdateAvailable, "gh3 update available");
        check(!rep.gh3.directInstallSupported && rep.gh3.requiresInstaller, "gh3 blocked direct install");
        check(rep.launcher.status == update::UpdateStatus::UpToDate, "downgrade refused");

        ir.nroNacpVersion = "2.0.0-local";
        auto newer = mgr.checkForUpdates(&ir);
        check(newer.gh3.status == update::UpdateStatus::UpToDate &&
                  newer.gh3.installedVersion == "2.0.0",
              "future local builds are reported without downgrading");

        ir.nroNacpVersion.clear();
        auto repUnk = mgr.checkForUpdates(&ir);
        check(repUnk.gh3.status == update::UpdateStatus::UnknownInstalledVersion, "gh3 unknown build");
    }

    // 5. Network / DNS / TLS / Timeout / Invalid Manifest -> NEVER UpToDate
    {
        FaultUpdateFs fs;
        update::UpdateConfig cfg;
        cfg.gh3ManifestUrl = gh3Url;
        cfg.launcherManifestUrl = lnUrl;
        cfg.installedLauncherVersion = "0.4.0";
        cfg.selfNroPath = selfPath;

        for (auto err : {update::HttpError::DnsError, update::HttpError::TlsError,
                         update::HttpError::Timeout}) {
            MockHttp http;
            http.textMap[gh3Url] = {err, 0, 0, "", "", "net err"};
            http.textMap[lnUrl] = {err, 0, 0, "", "", "net err"};
            update::UpdateManager mgr(http, fs);
            mgr.setConfig(cfg);
            auto rep = mgr.checkForUpdates(nullptr);
            check(rep.launcher.status == update::UpdateStatus::UnableToCheck, "net err unable to check");
            check(rep.gh3.status == update::UpdateStatus::UnableToCheck, "gh3 net err unable to check");
        }

        // Invalid JSON manifest
        MockHttp http;
        http.textMap[gh3Url] = {update::HttpError::Ok, 200, 0, "{bad json", "", ""};
        http.textMap[lnUrl] = {update::HttpError::Ok, 200, 0, "{\"schema\":99}", "", ""};
        update::UpdateManager mgr(http, fs);
        mgr.setConfig(cfg);
        auto rep = mgr.checkForUpdates(nullptr);
        check(rep.launcher.status == update::UpdateStatus::UnableToCheck &&
                  rep.launcher.error == update::UpdateError::InvalidManifest,
              "invalid launcher manifest");
        check(rep.gh3.status == update::UpdateStatus::UnableToCheck &&
                  rep.gh3.error == update::UpdateError::InvalidManifest,
              "invalid gh3 manifest");
    }

    // 6. Incompatible update (wrong product, min_launcher_version, min_hos_version)
    {
        MockHttp http;
        FaultUpdateFs fs;
        http.textMap[gh3Url] = {update::HttpError::Ok, 200, 0, makeGh3ManifestJson(false), "", ""};
        http.textMap[lnUrl] = {update::HttpError::Ok, 200, 0,
                               makeLauncherManifestJson("0.5.0", nroUrl, v050.size(), sha050,
                                                        "OtherApp"),
                               "", ""};
        update::UpdateManager mgr(http, fs);
        update::UpdateConfig cfg;
        cfg.gh3ManifestUrl = gh3Url;
        cfg.launcherManifestUrl = lnUrl;
        cfg.installedLauncherVersion = "0.4.0";
        cfg.selfNroPath = selfPath;
        cfg.runningHosVersion = "18.0.0";
        mgr.setConfig(cfg);
        auto rep1 = mgr.checkForUpdates(nullptr);
        check(rep1.launcher.status == update::UpdateStatus::IncompatibleUpdate, "wrong product incompatible");

        http.textMap[lnUrl] = {update::HttpError::Ok, 200, 0,
                               makeLauncherManifestJson("0.5.0", nroUrl, v050.size(), sha050,
                                                        "GH3-NS Launcher", "0.4.5", ""),
                               "", ""};
        auto rep2 = mgr.checkForUpdates(nullptr);
        check(rep2.launcher.status == update::UpdateStatus::IncompatibleUpdate, "min launcher version");

        http.textMap[lnUrl] = {update::HttpError::Ok, 200, 0,
                               makeLauncherManifestJson("0.5.0", nroUrl, v050.size(), sha050,
                                                        "GH3-NS Launcher", "", "19.0.0"),
                               "", ""};
        auto rep3 = mgr.checkForUpdates(nullptr);
        check(rep3.launcher.status == update::UpdateStatus::IncompatibleUpdate, "min HOS version");

        // Unknown installed launcher version
        cfg.installedLauncherVersion = "dev-unknown";
        mgr.setConfig(cfg);
        http.textMap[lnUrl] = {update::HttpError::Ok, 200, 0,
                               makeLauncherManifestJson("0.5.0", nroUrl, v050.size(), sha050), "", ""};
        auto rep4 = mgr.checkForUpdates(nullptr);
        check(rep4.launcher.status == update::UpdateStatus::UnknownInstalledVersion, "unknown installed ver");
    }

    // Helper for update-available check
    auto makeAvailable = [&](MockHttp& http, FaultUpdateFs& fs, const std::string& ver,
                             uint64_t sz, const std::string& sha) -> update::ComponentUpdateInfo {
        http.textMap[gh3Url] = {update::HttpError::Ok, 200, 0, makeGh3ManifestJson(false), "", ""};
        http.textMap[lnUrl] = {update::HttpError::Ok, 200, 0,
                               makeLauncherManifestJson(ver, nroUrl, sz, sha), "", ""};
        update::UpdateManager mgr(http, fs);
        update::UpdateConfig cfg;
        cfg.gh3ManifestUrl = gh3Url;
        cfg.launcherManifestUrl = lnUrl;
        cfg.installedLauncherVersion = "0.4.0";
        cfg.selfNroPath = selfPath;
        mgr.setConfig(cfg);
        auto rep = mgr.checkForUpdates(nullptr);
        check(rep.launcher.status == update::UpdateStatus::UpdateAvailable, "expected update available");
        return rep.launcher;
    };

    // 7. Negative download & verification cases
    {
        FaultUpdateFs fs;
        update::UpdateConfig cfg;
        cfg.gh3ManifestUrl = gh3Url;
        cfg.launcherManifestUrl = lnUrl;
        cfg.installedLauncherVersion = "0.4.0";
        cfg.selfNroPath = selfPath;

        // 7a. Insufficient space
        {
            MockHttp http;
            fs.forceLowSpace = true;
            auto info = makeAvailable(http, fs, "0.5.0", v050.size(), sha050);
            update::UpdateManager mgr(http, fs);
            mgr.setConfig(cfg);
            auto res = mgr.downloadAndInstallLauncher(info);
            check(!res.ok && res.error == update::UpdateError::InsufficientSpace, "insufficient space");
            fs.forceLowSpace = false;
        }
        // 7b. Interrupted download
        {
            MockHttp http;
            http.binMap[nroUrl] = v050;
            http.truncateHalf = true;
            auto info = makeAvailable(http, fs, "0.5.0", v050.size(), sha050);
            update::UpdateManager mgr(http, fs);
            mgr.setConfig(cfg);
            auto res = mgr.downloadAndInstallLauncher(info);
            check(!res.ok && res.error == update::UpdateError::DownloadFailed, "interrupted download");
            check(!fs.exists(update::UpdateManager::tempDownloadPath(selfPath)), "temp cleaned");
        }
        // 7c. Wrong size
        {
            MockHttp http;
            auto smaller = v050;
            smaller.resize(v050.size() - 16);
            http.binMap[nroUrl] = smaller;
            auto info = makeAvailable(http, fs, "0.5.0", v050.size(), sha050);
            update::UpdateManager mgr(http, fs);
            mgr.setConfig(cfg);
            auto res = mgr.downloadAndInstallLauncher(info);
            check(!res.ok && res.error == update::UpdateError::SizeMismatch, "size mismatch");
        }
        // 7d. Wrong SHA-256
        {
            MockHttp http;
            auto tampered = v050;
            tampered[128] ^= 0xFFu;
            http.binMap[nroUrl] = tampered;
            auto info = makeAvailable(http, fs, "0.5.0", v050.size(), sha050);
            update::UpdateManager mgr(http, fs);
            mgr.setConfig(cfg);
            auto res = mgr.downloadAndInstallLauncher(info);
            check(!res.ok && res.error == update::UpdateError::Sha256Mismatch, "sha256 mismatch");
        }
        // 7e. Corrupt / non-NRO binary (matching manifest size & hash, still rejected by NRO validator!)
        {
            MockHttp http;
            http.binMap[nroUrl] = corruptNro;
            auto info = makeAvailable(http, fs, "0.5.0", corruptNro.size(), shaCorrupt);
            update::UpdateManager mgr(http, fs);
            mgr.setConfig(cfg);
            auto res = mgr.downloadAndInstallLauncher(info);
            check(!res.ok && res.error == update::UpdateError::InvalidNro, "invalid NRO rejected");
        }
        // 7f. Wrong NACP product identity (valid NRO for GH3-NX instead of Launcher!)
        {
            MockHttp http;
            http.binMap[nroUrl] = wrongProd;
            auto info = makeAvailable(http, fs, "0.5.0", wrongProd.size(), shaWrongProd);
            update::UpdateManager mgr(http, fs);
            mgr.setConfig(cfg);
            auto res = mgr.downloadAndInstallLauncher(info);
            check(!res.ok && res.error == update::UpdateError::WrongProduct, "wrong product NRO rejected");
        }
        // 7g. NACP version mismatch with manifest
        {
            MockHttp http;
            http.binMap[nroUrl] = wrongVer;
            auto info = makeAvailable(http, fs, "0.5.0", wrongVer.size(), shaWrongVer);
            update::UpdateManager mgr(http, fs);
            mgr.setConfig(cfg);
            auto res = mgr.downloadAndInstallLauncher(info);
            check(!res.ok && res.error == update::UpdateError::IncompatibleArtifact,
                  "NACP version mismatch rejected");
        }
        // 7h. Cancellation mid-download
        {
            MockHttp http;
            http.binMap[nroUrl] = v050;
            std::atomic<bool> cancel{false};
            http.cancelMidDownload = true;
            http.cancelToTrip = &cancel;
            auto info = makeAvailable(http, fs, "0.5.0", v050.size(), sha050);
            update::UpdateManager mgr(http, fs);
            mgr.setConfig(cfg);
            auto res = mgr.downloadAndInstallLauncher(info, &cancel);
            check(!res.ok && res.error == update::UpdateError::Cancelled, "cancelled download");
            check(!fs.exists(update::UpdateManager::tempDownloadPath(selfPath)), "temp cleaned after cancel");
        }
        // Verify original v040 untouched after all negative cases
        check(sha256Of(readFileRaw(selfPath)) == sha040, "original preserved after negative tests");
    }

    // 8. Replacement failure -> automatic rollback to exact original v040
    {
        MockHttp http;
        http.binMap[nroUrl] = v050;
        FaultUpdateFs fs;
        fs.selfPathWatch = selfPath;
        fs.failRenameToSelf = true;
        auto info = makeAvailable(http, fs, "0.5.0", v050.size(), sha050);
        update::UpdateManager mgr(http, fs);
        update::UpdateConfig cfg;
        cfg.gh3ManifestUrl = gh3Url;
        cfg.launcherManifestUrl = lnUrl;
        cfg.installedLauncherVersion = "0.4.0";
        cfg.selfNroPath = selfPath;
        mgr.setConfig(cfg);

        auto res = mgr.downloadAndInstallLauncher(info);
        check(!res.ok && res.rolledBack && res.error == update::UpdateError::ReplaceFailedRolledBack,
              "replace failure rolled back");
        check(sha256Of(readFileRaw(selfPath)) == sha040, "original exact bytes after rollback");
        check(sha256Of(readFileRaw(update::UpdateManager::backupPath(selfPath))) == sha040,
              "backup remains intact after rollback");
    }

    // 9. Post-install hash mismatch -> automatic rollback to exact original v040
    {
        MockHttp http;
        http.binMap[nroUrl] = v050;
        FaultUpdateFs fs;
        fs.selfPathWatch = selfPath;
        auto info = makeAvailable(http, fs, "0.5.0", v050.size(), sha050);
        fs.hashSelfCount = 0;
        fs.corruptPostInstallHash = true;
        update::UpdateManager mgr(http, fs);
        update::UpdateConfig cfg;
        cfg.gh3ManifestUrl = gh3Url;
        cfg.launcherManifestUrl = lnUrl;
        cfg.installedLauncherVersion = "0.4.0";
        cfg.selfNroPath = selfPath;
        mgr.setConfig(cfg);

        auto res = mgr.downloadAndInstallLauncher(info);
        check(!res.ok && res.rolledBack && res.error == update::UpdateError::ReplaceFailedRolledBack,
              "post-install mismatch rolled back");
        check(sha256Of(readFileRaw(selfPath)) == sha040, "original exact bytes after post-verify rollback");
    }

    // 10. Successful self-update via background UpdateWorker (v040 -> v050) + verified backup
    {
        MockHttp http;
        http.binMap[nroUrl] = v050;
        FaultUpdateFs fs;
        http.textMap[gh3Url] = {update::HttpError::Ok, 200, 0, makeGh3ManifestJson(false), "", ""};
        http.textMap[lnUrl] = {update::HttpError::Ok, 200, 0,
                               makeLauncherManifestJson("0.5.0", nroUrl, v050.size(), sha050), "", ""};
        update::UpdateManager mgr(http, fs);
        update::UpdateConfig cfg;
        cfg.gh3ManifestUrl = gh3Url;
        cfg.launcherManifestUrl = lnUrl;
        cfg.installedLauncherVersion = "0.4.0";
        cfg.selfNroPath = selfPath;
        mgr.setConfig(cfg);

        update::UpdateWorker worker;
        install::InstallationReport dummy{};
        check(worker.startCheck(mgr, dummy), "worker startCheck");
        while (!worker.hasFinished()) ::usleep(1000);
        update::CheckReport cr;
        check(worker.takeCheckResult(cr) && cr.launcher.status == update::UpdateStatus::UpdateAvailable,
              "worker check result");

        check(worker.startInstall(mgr, cr.launcher), "worker startInstall");
        while (!worker.hasFinished()) ::usleep(1000);
        update::InstallResult ir;
        check(worker.takeInstallResult(ir) && ir.ok && ir.restartReady, "worker install result");
        check(ir.installedVersion == "0.5.0" && ir.installedSha256 == sha050, "installed metadata");
        check(sha256Of(readFileRaw(selfPath)) == sha050, "new v050 installed on disk");
        check(sha256Of(readFileRaw(update::UpdateManager::backupPath(selfPath))) == sha040,
              "previous v040 preserved in verified backup");
    }

    // 11. Recovery when updated executable is damaged/missing -> recoverIfNeeded restores v040 from .bak
    {
        MockHttp http;
        FaultUpdateFs fs;
        update::UpdateManager mgr(http, fs);
        // Simulate corrupt/truncated executable + leftover temp file
        writeFileRaw(selfPath, {0x00, 0x01, 0x02});
        writeFileRaw(update::UpdateManager::tempDownloadPath(selfPath), {0xDE, 0xAD});
        auto rec = mgr.recoverIfNeeded(selfPath);
        check(rec.cleanedTemp && rec.restoredFromBackup && !rec.failed, "recovered from backup");
        check(!fs.exists(update::UpdateManager::tempDownloadPath(selfPath)), "stale temp removed");
        check(sha256Of(readFileRaw(selfPath)) == sha040, "recovered exact previous v040");
    }

    // 12. Unrelated file untouched byte-for-byte throughout all tests
    check(readFileRaw(unrelatedPath) == unrelatedBytes, "unrelated file preserved");

    // Cleanup temp directory
    ::unlink(selfPath.c_str());
    ::unlink(update::UpdateManager::backupPath(selfPath).c_str());
    ::unlink(update::UpdateManager::backupShaPath(selfPath).c_str());
    ::unlink(unrelatedPath.c_str());
    ::rmdir(tmpDir.c_str());

    std::printf("update_manager tests passed\n");
    return 0;
}
