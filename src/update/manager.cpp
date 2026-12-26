#include "update/manager.hpp"
#include "install/manifest.hpp"
#include "install/paths.hpp"
#include "install/sha256.hpp"
#include "update/json_min.hpp"
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace update {
namespace {

uint64_t nowMs() {
    auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
}

UpdateError mapHttpError(HttpError err) {
    switch (err) {
    case HttpError::Ok: return UpdateError::None;
    case HttpError::DnsError: return UpdateError::DnsError;
    case HttpError::TlsError: return UpdateError::TlsError;
    case HttpError::Timeout: return UpdateError::Timeout;
    case HttpError::Cancelled: return UpdateError::Cancelled;
    default: return UpdateError::DownloadFailed;
    }
}

std::string trimLine(std::string_view s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n'))
        --b;
    return std::string(s.substr(a, b - a));
}

} // namespace

bool PosixUpdateFs::exists(const std::string& path) const {
    struct stat st{};
    return ::stat(path.c_str(), &st) == 0;
}

install::FsError PosixUpdateFs::fileSize(const std::string& path, uint64_t& outSize) const {
    outSize = 0;
    struct stat st{};
#ifdef __SWITCH__
    if (::stat(path.c_str(), &st) != 0) return install::PosixReadOnlyFs::mapErrno(errno);
#else
    if (::lstat(path.c_str(), &st) != 0) return install::PosixReadOnlyFs::mapErrno(errno);
    if (S_ISLNK(st.st_mode)) return install::FsError::SymlinkRejected;
#endif
    if (!S_ISREG(st.st_mode)) return install::FsError::NotFile;
    if (st.st_size < 0) return install::FsError::IoError;
    outSize = static_cast<uint64_t>(st.st_size);
    return install::FsError::Ok;
}

install::FsError PosixUpdateFs::freeSpace(const std::string& dirPath, uint64_t& outBytes) const {
    install::PosixReadOnlyFs ro;
    return ro.freeSpace(dirPath, outBytes);
}

install::FsError PosixUpdateFs::readSmallText(const std::string& path, std::string& out) const {
    out.clear();
    uint64_t sz = 0;
    install::FsError err = fileSize(path, sz);
    if (err != install::FsError::Ok) return err;
    if (sz > 4096u) return install::FsError::IoError;
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return install::PosixReadOnlyFs::mapErrno(errno);
    out.resize(static_cast<size_t>(sz));
    size_t got = sz ? std::fread(out.data(), 1, out.size(), f) : 0u;
    bool fe = std::ferror(f) != 0;
    std::fclose(f);
    if (fe || got != out.size()) {
        out.clear();
        return install::FsError::IoError;
    }
    return install::FsError::Ok;
}

install::FsError PosixUpdateFs::writeSmallTextAndSync(const std::string& path,
                                                      const std::string& text) const {
    int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return install::PosixReadOnlyFs::mapErrno(errno);
    size_t off = 0;
    bool ok = true;
    while (off < text.size()) {
        ssize_t n = ::write(fd, text.data() + off, text.size() - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            ok = false;
            break;
        }
        if (n == 0) {
            ok = false;
            break;
        }
        off += static_cast<size_t>(n);
    }
    if (ok && ::fsync(fd) != 0) ok = false;
    if (::close(fd) != 0) ok = false;
    return ok ? install::FsError::Ok : install::FsError::IoError;
}

install::FsError PosixUpdateFs::copyFileAndSync(const std::string& src,
                                                const std::string& dst) const {
    int inFd = ::open(src.c_str(), O_RDONLY);
    if (inFd < 0) return install::PosixReadOnlyFs::mapErrno(errno);
    int outFd = ::open(dst.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (outFd < 0) {
        int e = errno;
        ::close(inFd);
        return install::PosixReadOnlyFs::mapErrno(e);
    }
    uint8_t buf[32768];
    bool ok = true;
    for (;;) {
        ssize_t r = ::read(inFd, buf, sizeof buf);
        if (r < 0) {
            if (errno == EINTR) continue;
            ok = false;
            break;
        }
        if (r == 0) break;
        ssize_t off = 0;
        while (off < r) {
            ssize_t w = ::write(outFd, buf + off, static_cast<size_t>(r - off));
            if (w < 0) {
                if (errno == EINTR) continue;
                ok = false;
                break;
            }
            if (w == 0) {
                ok = false;
                break;
            }
            off += w;
        }
        if (!ok) break;
    }
    if (ok && ::fsync(outFd) != 0) ok = false;
    if (::close(outFd) != 0) ok = false;
    ::close(inFd);
    if (!ok) {
        ::unlink(dst.c_str());
        return install::FsError::IoError;
    }
    return install::FsError::Ok;
}

install::FsError PosixUpdateFs::renameFile(const std::string& from, const std::string& to) const {
    if (::rename(from.c_str(), to.c_str()) != 0) {
        return install::PosixReadOnlyFs::mapErrno(errno);
    }
    return install::FsError::Ok;
}

install::FsError PosixUpdateFs::removeFile(const std::string& path) const {
    if (::unlink(path.c_str()) != 0) {
        if (errno == ENOENT) return install::FsError::NotFound;
        return install::PosixReadOnlyFs::mapErrno(errno);
    }
    return install::FsError::Ok;
}

install::FsError PosixUpdateFs::hashFileSha256(const std::string& path,
                                               std::string& outHex,
                                               uint64_t& outBytes,
                                               const std::atomic<bool>* cancel) const {
    outHex.clear();
    outBytes = 0;
    int fd = ::open(path.c_str(), O_RDONLY);
    if (fd < 0) return install::PosixReadOnlyFs::mapErrno(errno);
    install::Sha256 sha;
    uint8_t buf[32768];
    for (;;) {
        if (cancel && cancel->load()) {
            ::close(fd);
            return install::FsError::IoError;
        }
        ssize_t r = ::read(fd, buf, sizeof buf);
        if (r < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            return install::FsError::IoError;
        }
        if (r == 0) break;
        sha.update(buf, static_cast<size_t>(r));
        outBytes += static_cast<uint64_t>(r);
    }
    ::close(fd);
    outHex = install::Sha256::toHex(sha.finish());
    return install::FsError::Ok;
}

bool PosixUpdateFs::validateNroIdentity(const std::string& path,
                                        uint64_t fileSize,
                                        std::string& outNacpName,
                                        std::string& outNacpVersion) const {
    outNacpName.clear();
    outNacpVersion.clear();
    install::PosixReadOnlyFs ro;
    install::InstallationReport tmp{};
    if (!install::Manager::validateNroHeader(ro, path, fileSize, tmp)) return false;
    if (!tmp.nroStructValid) return false;
    outNacpName = tmp.nroNacpName;
    outNacpVersion = tmp.nroNacpVersion;
    return true;
}

UpdateManager::UpdateManager(HttpClient& http, const UpdateFs& fs) : http_(http), fs_(fs) {}

std::string UpdateManager::parentDir(const std::string& path) {
    size_t slash = path.rfind('/');
    if (slash == std::string::npos) return {};
    if (slash == 0) return "/";
    return path.substr(0, slash);
}

std::string UpdateManager::tempDownloadPath(const std::string& selfPath) {
    std::string dir = parentDir(selfPath);
    if (dir.empty()) return ".gh3ns-launcher-update.nro.tmp";
    if (dir.back() == '/') return dir + ".gh3ns-launcher-update.nro.tmp";
    return dir + "/.gh3ns-launcher-update.nro.tmp";
}

std::string UpdateManager::backupPath(const std::string& selfPath) {
    return selfPath + ".bak";
}

std::string UpdateManager::backupTempPath(const std::string& selfPath) {
    std::string dir = parentDir(selfPath);
    if (dir.empty()) return ".gh3ns-launcher-backup.nro.tmp";
    if (dir.back() == '/') return dir + ".gh3ns-launcher-backup.nro.tmp";
    return dir + "/.gh3ns-launcher-backup.nro.tmp";
}

std::string UpdateManager::backupShaPath(const std::string& selfPath) {
    return selfPath + ".bak.sha256";
}

const char* UpdateManager::statusLabel(UpdateStatus st) {
    switch (st) {
    case UpdateStatus::Idle: return "Not checked";
    case UpdateStatus::UpToDate: return "Up to date";
    case UpdateStatus::UpdateAvailable: return "Update available";
    case UpdateStatus::UnknownInstalledVersion: return "Unknown installed version";
    case UpdateStatus::UnableToCheck: return "Unable to check";
    case UpdateStatus::UpdateUnavailable: return "Update unavailable";
    case UpdateStatus::IncompatibleUpdate: return "Incompatible update";
    }
    return "Unknown";
}

const char* UpdateManager::errorLabel(UpdateError err) {
    switch (err) {
    case UpdateError::None: return "OK";
    case UpdateError::NotAvailable: return "No installable update available";
    case UpdateError::InvalidSelfPath: return "Invalid launcher executable path";
    case UpdateError::InvalidManifest: return "Invalid update manifest";
    case UpdateError::IncompatibleArtifact: return "Update is incompatible with this system";
    case UpdateError::InsufficientSpace: return "Insufficient SD card space";
    case UpdateError::DownloadFailed: return "Download failed";
    case UpdateError::DnsError: return "DNS lookup failed";
    case UpdateError::TlsError: return "TLS certificate validation failed";
    case UpdateError::Timeout: return "Network request timed out";
    case UpdateError::Cancelled: return "Operation cancelled";
    case UpdateError::SizeMismatch: return "Downloaded size does not match manifest";
    case UpdateError::Sha256Mismatch: return "SHA-256 verification failed";
    case UpdateError::InvalidNro: return "Downloaded file is not a valid NRO";
    case UpdateError::WrongProduct: return "Downloaded NRO is not GH3-NS Launcher";
    case UpdateError::BackupFailed: return "Failed to create verified backup";
    case UpdateError::WriteFailed: return "Failed to write update file";
    case UpdateError::ReplaceFailedPreserved: return "Install failed; current launcher preserved";
    case UpdateError::ReplaceFailedRolledBack: return "Install failed; restored previous launcher";
    case UpdateError::ReplaceFailedNeedsRecovery:
        return "Install failed; rename .nro.bak to recover";
    }
    return "Update error";
}

bool UpdateManager::parseLauncherManifest(std::string_view jsonText, LauncherManifest& out) {
    out = {};
    JsonValue root;
    if (!JsonParser::parse(jsonText, root) || !root.isObject()) return false;

    const JsonValue* schema = root.find("schema");
    const JsonValue* product = root.find("product");
    const JsonValue* version = root.find("version");
    const JsonValue* url = root.find("url");
    const JsonValue* size = root.find("size");
    const JsonValue* sha = root.find("sha256");
    if (!schema || !schema->isNumber() || !schema->isUint || schema->uintVal != 1u) return false;
    if (!product || !product->isString() || product->strVal.empty()) return false;
    if (!version || !version->isString()) return false;
    SemVer sv;
    if (!parseSemVer(version->strVal, sv)) return false;
    if (!url || !url->isString() || !isSafeHttpsUrl(url->strVal)) return false;
    if (!size || !size->isNumber() || !size->isUint) return false;
    if (size->uintVal < kMinNroBytes || size->uintVal > kMaxLauncherNroBytes) return false;
    if (!sha || !sha->isString() || !isValidSha256Hex(sha->strVal)) return false;

    out.schema = static_cast<int>(schema->uintVal);
    out.product = product->strVal;
    out.version = version->strVal;
    out.url = url->strVal;
    out.size = size->uintVal;
    out.sha256 = toLowerHex(sha->strVal);

    if (const JsonValue* notes = root.find("notes"); notes && notes->isString()) {
        out.notes = notes->strVal;
    }
    if (const JsonValue* minL = root.find("min_launcher_version"); minL && minL->isString()) {
        out.minLauncherVersion = minL->strVal;
    }
    if (const JsonValue* minH = root.find("min_hos_version"); minH && minH->isString()) {
        out.minHosVersion = minH->strVal;
    }
    return true;
}

bool UpdateManager::parseGh3Manifest(std::string_view jsonText, Gh3ManifestInfo& out) {
    out = {};
    JsonValue root;
    if (!JsonParser::parse(jsonText, root) || !root.isObject()) return false;

    const JsonValue* schema = root.find("schema");
    if (!schema || !schema->isNumber() || !schema->isUint || schema->uintVal != 1u) return false;
    out.schema = static_cast<int>(schema->uintVal);

    if (const JsonValue* mv = root.find("manifest_version"); mv && mv->isString()) {
        out.manifestVersion = mv->strVal;
    }

    const JsonValue* dist = root.find("distribution");
    if (!dist || !dist->isObject()) return false;
    if (const JsonValue* pub = dist->find("public_binaries_authorized"); pub && pub->isBool()) {
        out.publicBinariesAuthorized = pub->boolVal;
    }
    if (const JsonValue* note = dist->find("note"); note && note->isString()) {
        out.distributionNote = note->strVal;
    }

    const JsonValue* defBuild = root.find("default_build");
    if (!defBuild || !defBuild->isObject()) return false;
    const JsonValue* multi5 = defBuild->find("x360-multi5");
    if (!multi5 || !multi5->isString() || multi5->strVal.empty()) return false;
    out.latestBuildId = multi5->strVal;

    const JsonValue* builds = root.find("builds");
    if (!builds || !builds->isArray()) return false;
    bool foundDefault = false;
    for (const auto& b : builds->arrVal) {
        if (!b.isObject()) continue;
        const JsonValue* id = b.find("id");
        if (!id || !id->isString() || id->strVal != out.latestBuildId) continue;
        foundDefault = true;
        if (const JsonValue* files = b.find("files"); files && files->isObject()) {
            if (const JsonValue* nro = files->find("nro"); nro && nro->isObject()) {
                if (const JsonValue* sha = nro->find("sha256");
                    sha && sha->isString() && isValidSha256Hex(sha->strVal)) {
                    out.latestNroSha256 = toLowerHex(sha->strVal);
                }
                if (const JsonValue* sz = nro->find("size"); sz && sz->isNumber() && sz->isUint) {
                    out.latestNroSize = sz->uintVal;
                }
            }
        }
        if (const JsonValue* ui = b.find("updates_installations"); ui && ui->isArray()) {
            for (const auto& h : ui->arrVal) {
                if (h.isString() && isValidSha256Hex(h.strVal)) {
                    out.knownOlderHashes.push_back(toLowerHex(h.strVal));
                }
            }
        }
        break;
    }
    if (!foundDefault) return false;

    if (const JsonValue* ki = root.find("known_installations"); ki && ki->isObject()) {
        for (const auto& kv : ki->objVal) {
            if (isValidSha256Hex(kv.first) && kv.second.isString()) {
                std::string low = toLowerHex(kv.first);
                out.knownInstallations.emplace_back(low, kv.second.strVal);
                if (low == out.latestNroSha256 && out.releaseNotes.empty()) {
                    out.releaseNotes = kv.second.strVal;
                }
            }
        }
    }
    return true;
}

RecoveryResult UpdateManager::recoverIfNeeded(const std::string& selfPath) const {
    RecoveryResult res{};
    if (!install::isSafeExecutablePath(selfPath)) return res;

    // 1. Always clean up any interrupted temporary files.
    const std::string tmpDl = tempDownloadPath(selfPath);
    const std::string tmpBak = backupTempPath(selfPath);
    if (fs_.exists(tmpDl)) {
        if (fs_.removeFile(tmpDl) == install::FsError::Ok) res.cleanedTemp = true;
    }
    if (fs_.exists(tmpBak)) {
        if (fs_.removeFile(tmpBak) == install::FsError::Ok) res.cleanedTemp = true;
    }

    // 2. Check if selfPath is intact; if missing or invalid NRO, restore from verified backup.
    bool selfValid = false;
    uint64_t selfSz = 0;
    if (fs_.fileSize(selfPath, selfSz) == install::FsError::Ok && selfSz >= kMinNroBytes) {
        std::string nName, nVer;
        selfValid = fs_.validateNroIdentity(selfPath, selfSz, nName, nVer) &&
                    nName == kLauncherProductName;
    }
    if (selfValid) return res;

    const std::string bak = backupPath(selfPath);
    uint64_t bakSz = 0;
    if (fs_.fileSize(bak, bakSz) != install::FsError::Ok || bakSz < kMinNroBytes) {
        res.failed = true;
        res.detail = "Executable damaged and no valid backup found";
        return res;
    }
    std::string bakName, bakVer;
    if (!fs_.validateNroIdentity(bak, bakSz, bakName, bakVer) || bakName != kLauncherProductName) {
        res.failed = true;
        res.detail = "Backup NRO failed structural or product verification";
        return res;
    }

    std::string expectedBakSha;
    if (fs_.readSmallText(backupShaPath(selfPath), expectedBakSha) == install::FsError::Ok) {
        expectedBakSha = toLowerHex(trimLine(expectedBakSha));
        if (isValidSha256Hex(expectedBakSha)) {
            std::string actualBakSha;
            uint64_t hashed = 0;
            if (fs_.hashFileSha256(bak, actualBakSha, hashed) != install::FsError::Ok ||
                actualBakSha != expectedBakSha) {
                res.failed = true;
                res.detail = "Backup SHA-256 verification failed";
                return res;
            }
        }
    }

    // Copy backup -> selfPath (never destroy the only valid backup!).
    std::string bakHash;
    uint64_t bakBytes = 0;
    if (fs_.hashFileSha256(bak, bakHash, bakBytes) != install::FsError::Ok) {
        res.failed = true;
        res.detail = "Unable to hash backup during recovery";
        return res;
    }
    if (fs_.copyFileAndSync(bak, selfPath) != install::FsError::Ok) {
        res.failed = true;
        res.detail = "Failed to copy backup over damaged executable";
        return res;
    }
    std::string restoredHash;
    uint64_t restoredBytes = 0;
    if (fs_.hashFileSha256(selfPath, restoredHash, restoredBytes) != install::FsError::Ok ||
        restoredHash != bakHash) {
        res.failed = true;
        res.detail = "Restored executable failed SHA-256 verification";
        return res;
    }
    res.restoredFromBackup = true;
    res.detail = "Recovered launcher executable from verified backup";
    return res;
}

CheckReport UpdateManager::checkForUpdates(const install::InstallationReport* installReport,
                                           const std::atomic<bool>* cancel) {
    const uint64_t t0 = nowMs();
    CheckReport report{};
    report.checked = true;

    // -------------------------------------------------------------------------
    // 1. GH3-NS Update Check (reuses Installation Manager + gh3-ns-installer manifest)
    // -------------------------------------------------------------------------
    auto& gh3 = report.gh3;
    gh3.installerUrl = kOfficialInstallerUrl;
    gh3.directInstallSupported = false;
    gh3.requiresInstaller = true;

    bool gh3Exists = installReport && installReport->nroExists && !installReport->executablePath.empty();
    if (!gh3Exists) {
        gh3.installedVersion = "Not found";
    } else if (installReport->nroHashed && !installReport->nroSha256.empty()) {
        gh3.installedSha256 = toLowerHex(installReport->nroSha256);
        gh3.installedVersion = installReport->verifiedBuildId.empty()
                                   ? "Unknown build"
                                   : installReport->verifiedBuildId;
    } else {
        // Compute exact SHA-256 incrementally in this background check so version detection
        // is cryptographically grounded even before visiting Installation Status.
        std::string sha;
        uint64_t hashedBytes = 0;
        if (fs_.hashFileSha256(installReport->executablePath, sha, hashedBytes, cancel) ==
            install::FsError::Ok) {
            gh3.installedSha256 = toLowerHex(sha);
            if (const auto* b = install::findBuildBySha256(install::kDefaultManifest, gh3.installedSha256)) {
                gh3.installedVersion = b->id;
            } else {
                gh3.installedVersion = "Unknown build";
            }
        } else {
            gh3.installedVersion = "Unknown build";
        }
    }

    if (cancel && cancel->load()) {
        gh3.status = UpdateStatus::UnableToCheck;
        gh3.error = UpdateError::Cancelled;
        gh3.statusDetail = errorLabel(UpdateError::Cancelled);
        report.launcher.installedVersion = cfg_.installedLauncherVersion;
        report.launcher.status = UpdateStatus::UnableToCheck;
        report.launcher.error = UpdateError::Cancelled;
        report.launcher.statusDetail = errorLabel(UpdateError::Cancelled);
        report.checkDurationMs = nowMs() - t0;
        return report;
    }

    HttpResponse gh3Resp = http_.getText(cfg_.gh3ManifestUrl, kMaxManifestBytes, cancel);
    if (gh3Resp.error != HttpError::Ok) {
        gh3.status = UpdateStatus::UnableToCheck;
        gh3.error = mapHttpError(gh3Resp.error);
        gh3.statusDetail = CurlHttpClient::errorLabel(gh3Resp.error);
    } else {
        Gh3ManifestInfo gm{};
        if (!parseGh3Manifest(gh3Resp.body, gm)) {
            gh3.status = UpdateStatus::UnableToCheck;
            gh3.error = UpdateError::InvalidManifest;
            gh3.statusDetail = errorLabel(UpdateError::InvalidManifest);
        } else {
            gh3.latestVersion = gm.latestBuildId;
            gh3.releaseNotes = gm.releaseNotes.empty() ? ("Manifest " + gm.manifestVersion) : gm.releaseNotes;
            // Phase 6.1 finding: public_binaries_authorized is false because gh3-nx.nro contains
            // recompiled guest code. Direct download is never enabled when unauthorized.
            gh3.directInstallSupported = false;
            gh3.requiresInstaller = true;

            if (!gh3Exists) {
                gh3.status = UpdateStatus::UpdateUnavailable;
                gh3.statusDetail = "Requires GH3-NS Installer";
            } else if (!gh3.installedSha256.empty() && gh3.installedSha256 == gm.latestNroSha256) {
                gh3.status = UpdateStatus::UpToDate;
                gh3.statusDetail = "Installed build matches latest manifest";
            } else {
                bool isKnownOlder = false;
                for (const auto& h : gm.knownOlderHashes) {
                    if (h == gh3.installedSha256 && h != gm.latestNroSha256) {
                        isKnownOlder = true;
                        break;
                    }
                }
                if (isKnownOlder) {
                    gh3.status = UpdateStatus::UpdateAvailable;
                    gh3.statusDetail = "Auto-update blocked (use GH3-NS Installer)";
                } else {
                    gh3.status = UpdateStatus::UnknownInstalledVersion;
                    gh3.statusDetail = "Unlisted or custom GH3-NS build";
                }
            }
        }
    }

    // -------------------------------------------------------------------------
    // 2. GH3-NS Launcher Update Check
    // -------------------------------------------------------------------------
    auto& ln = report.launcher;
    ln.installedVersion = cfg_.installedLauncherVersion;
    ln.directInstallSupported = false;
    ln.requiresInstaller = false;
    if (!cfg_.selfNroPath.empty() && install::isSafeExecutablePath(cfg_.selfNroPath)) {
        std::string sha;
        uint64_t sz = 0;
        if (fs_.hashFileSha256(cfg_.selfNroPath, sha, sz, cancel) == install::FsError::Ok) {
            ln.installedSha256 = toLowerHex(sha);
        }
    }

    if (cancel && cancel->load()) {
        ln.status = UpdateStatus::UnableToCheck;
        ln.error = UpdateError::Cancelled;
        ln.statusDetail = errorLabel(UpdateError::Cancelled);
        report.checkDurationMs = nowMs() - t0;
        return report;
    }

    HttpResponse lnResp = http_.getText(cfg_.launcherManifestUrl, kMaxManifestBytes, cancel);
    if (lnResp.error != HttpError::Ok) {
        ln.status = UpdateStatus::UnableToCheck;
        ln.error = mapHttpError(lnResp.error);
        ln.statusDetail = CurlHttpClient::errorLabel(lnResp.error);
        report.checkDurationMs = nowMs() - t0;
        return report;
    }

    LauncherManifest lm{};
    if (!parseLauncherManifest(lnResp.body, lm)) {
        ln.status = UpdateStatus::UnableToCheck;
        ln.error = UpdateError::InvalidManifest;
        ln.statusDetail = errorLabel(UpdateError::InvalidManifest);
        report.checkDurationMs = nowMs() - t0;
        return report;
    }

    ln.latestVersion = lm.version;
    ln.releaseNotes = lm.notes.empty() ? ("GH3-NS Launcher " + lm.version) : lm.notes;
    ln.launcherManifest = lm;

    // Product identity compatibility check
    if (lm.product != kLauncherProductName) {
        ln.status = UpdateStatus::IncompatibleUpdate;
        ln.error = UpdateError::IncompatibleArtifact;
        ln.statusDetail = "Manifest product mismatch";
        report.checkDurationMs = nowMs() - t0;
        return report;
    }

    SemVer installedSv{}, remoteSv{};
    if (!parseSemVer(cfg_.installedLauncherVersion, installedSv)) {
        ln.status = UpdateStatus::UnknownInstalledVersion;
        ln.statusDetail = "Unrecognized installed launcher version";
        report.checkDurationMs = nowMs() - t0;
        return report;
    }
    parseSemVer(lm.version, remoteSv);

    // Optional compatibility constraints
    if (!lm.minLauncherVersion.empty()) {
        SemVer minLv{};
        if (!parseSemVer(lm.minLauncherVersion, minLv) || compareSemVer(installedSv, minLv) < 0) {
            ln.status = UpdateStatus::IncompatibleUpdate;
            ln.error = UpdateError::IncompatibleArtifact;
            ln.statusDetail = "Requires newer base launcher version";
            report.checkDurationMs = nowMs() - t0;
            return report;
        }
    }
    if (!lm.minHosVersion.empty() && !cfg_.runningHosVersion.empty()) {
        SemVer minHos{}, curHos{};
        if (parseSemVer(lm.minHosVersion, minHos) && parseSemVer(cfg_.runningHosVersion, curHos) &&
            compareSemVer(curHos, minHos) < 0) {
            ln.status = UpdateStatus::IncompatibleUpdate;
            ln.error = UpdateError::IncompatibleArtifact;
            ln.statusDetail = "Requires Horizon OS " + lm.minHosVersion + "+";
            report.checkDurationMs = nowMs() - t0;
            return report;
        }
    }

    int cmp = compareSemVer(remoteSv, installedSv);
    if (cmp <= 0) {
        // Equal or older remote version: never downgrade automatically.
        ln.status = UpdateStatus::UpToDate;
        ln.statusDetail = (cmp == 0) ? "Running latest version" : "Installed version is newer";
        ln.directInstallSupported = false;
    } else {
        ln.status = UpdateStatus::UpdateAvailable;
        ln.statusDetail = "Ready to download & install";
        ln.directInstallSupported = true;
    }

    report.checkDurationMs = nowMs() - t0;
    return report;
}

InstallResult UpdateManager::downloadAndInstallLauncher(const ComponentUpdateInfo& launcherInfo,
                                                        const std::atomic<bool>* cancel,
                                                        ProgressCallback onProgress) {
    InstallResult res{};
    auto emit = [&](InstallPhase ph, uint64_t dl, uint64_t tot) {
        if (onProgress) onProgress({ph, dl, tot});
    };

    // 1. Guard preconditions
    if (launcherInfo.status != UpdateStatus::UpdateAvailable ||
        !launcherInfo.directInstallSupported) {
        res.error = UpdateError::NotAvailable;
        res.detail = errorLabel(res.error);
        emit(InstallPhase::Failed, 0, 0);
        return res;
    }

    const LauncherManifest& lm = launcherInfo.launcherManifest;
    if (lm.product != kLauncherProductName || !isSafeHttpsUrl(lm.url) ||
        lm.size < kMinNroBytes || lm.size > kMaxLauncherNroBytes || !isValidSha256Hex(lm.sha256)) {
        res.error = UpdateError::InvalidManifest;
        res.detail = errorLabel(res.error);
        emit(InstallPhase::Failed, 0, 0);
        return res;
    }

    // Never downgrade
    SemVer instSv{}, remSv{};
    if (!parseSemVer(cfg_.installedLauncherVersion, instSv) || !parseSemVer(lm.version, remSv) ||
        compareSemVer(remSv, instSv) <= 0) {
        res.error = UpdateError::NotAvailable;
        res.detail = "Refusing downgrade or non-newer version";
        emit(InstallPhase::Failed, 0, 0);
        return res;
    }

    if (cfg_.selfNroPath.empty() || !install::isSafeExecutablePath(cfg_.selfNroPath)) {
        res.error = UpdateError::InvalidSelfPath;
        res.detail = errorLabel(res.error);
        emit(InstallPhase::Failed, 0, 0);
        return res;
    }
    if (!fs_.exists(cfg_.selfNroPath)) {
        res.error = UpdateError::InvalidSelfPath;
        res.detail = "Current launcher NRO not found on storage";
        emit(InstallPhase::Failed, 0, 0);
        return res;
    }

    const std::string selfDir = parentDir(cfg_.selfNroPath);
    const std::string tmpPath = tempDownloadPath(cfg_.selfNroPath);
    const std::string bakPath = backupPath(cfg_.selfNroPath);
    const std::string bakTmpPath = backupTempPath(cfg_.selfNroPath);
    const std::string bakShaFile = backupShaPath(cfg_.selfNroPath);

    // 2. Check free space (enough for temp download + verified backup + safety margin)
    uint64_t freeBytes = 0;
    uint64_t requiredBytes = lm.size * 2u + kFreeSpaceSafetyMargin;
    if (fs_.freeSpace(selfDir, freeBytes) != install::FsError::Ok || freeBytes < requiredBytes) {
        res.error = UpdateError::InsufficientSpace;
        res.detail = errorLabel(res.error);
        emit(InstallPhase::Failed, 0, 0);
        return res;
    }

    // Clean any stale temp file first
    if (fs_.exists(tmpPath)) fs_.removeFile(tmpPath);

    // 3. Stream download over strict HTTPS directly to temporary file
    emit(InstallPhase::Downloading, 0, lm.size);
    const uint64_t dlStart = nowMs();
    HttpResponse dlResp = http_.downloadToFile(
        lm.url, tmpPath, lm.size, cancel,
        [&](uint64_t got, uint64_t total) {
            emit(InstallPhase::Downloading, got, total ? total : lm.size);
        });
    res.downloadMs = nowMs() - dlStart;
    res.bytesDownloaded = dlResp.bytesReceived;

    if (dlResp.error != HttpError::Ok) {
        fs_.removeFile(tmpPath);
        if (dlResp.error == HttpError::TooLarge) {
            res.error = UpdateError::SizeMismatch;
        } else {
            res.error = mapHttpError(dlResp.error);
        }
        res.detail = CurlHttpClient::errorLabel(dlResp.error);
        emit(res.error == UpdateError::Cancelled ? InstallPhase::Cancelled : InstallPhase::Failed,
             dlResp.bytesReceived, lm.size);
        return res;
    }

    if (cancel && cancel->load()) {
        fs_.removeFile(tmpPath);
        res.error = UpdateError::Cancelled;
        res.detail = errorLabel(res.error);
        emit(InstallPhase::Cancelled, dlResp.bytesReceived, lm.size);
        return res;
    }

    // 4. Verify downloaded file on disk: size, SHA-256, NRO structure, NACP product & version
    emit(InstallPhase::Verifying, lm.size, lm.size);
    const uint64_t verStart = nowMs();

    uint64_t diskSize = 0;
    if (fs_.fileSize(tmpPath, diskSize) != install::FsError::Ok || diskSize != lm.size) {
        fs_.removeFile(tmpPath);
        res.error = UpdateError::SizeMismatch;
        res.detail = errorLabel(res.error);
        emit(InstallPhase::Failed, dlResp.bytesReceived, lm.size);
        return res;
    }

    std::string diskSha;
    uint64_t hashedBytes = 0;
    if (fs_.hashFileSha256(tmpPath, diskSha, hashedBytes, cancel) != install::FsError::Ok) {
        fs_.removeFile(tmpPath);
        res.error = (cancel && cancel->load()) ? UpdateError::Cancelled : UpdateError::WriteFailed;
        res.detail = errorLabel(res.error);
        emit(res.error == UpdateError::Cancelled ? InstallPhase::Cancelled : InstallPhase::Failed,
             0, lm.size);
        return res;
    }
    if (hashedBytes != lm.size) {
        fs_.removeFile(tmpPath);
        res.error = UpdateError::SizeMismatch;
        res.detail = errorLabel(res.error);
        emit(InstallPhase::Failed, 0, lm.size);
        return res;
    }
    if (toLowerHex(diskSha) != lm.sha256 ||
        (!dlResp.sha256.empty() && toLowerHex(dlResp.sha256) != lm.sha256)) {
        fs_.removeFile(tmpPath);
        res.error = UpdateError::Sha256Mismatch;
        res.detail = errorLabel(res.error);
        emit(InstallPhase::Failed, 0, lm.size);
        return res;
    }

    std::string nacpName, nacpVersion;
    if (!fs_.validateNroIdentity(tmpPath, diskSize, nacpName, nacpVersion)) {
        fs_.removeFile(tmpPath);
        res.error = UpdateError::InvalidNro;
        res.detail = errorLabel(res.error);
        emit(InstallPhase::Failed, 0, lm.size);
        return res;
    }
    if (nacpName != kLauncherProductName) {
        fs_.removeFile(tmpPath);
        res.error = UpdateError::WrongProduct;
        res.detail = errorLabel(res.error);
        emit(InstallPhase::Failed, 0, lm.size);
        return res;
    }
    if (!nacpVersion.empty() && nacpVersion != lm.version) {
        fs_.removeFile(tmpPath);
        res.error = UpdateError::IncompatibleArtifact;
        res.detail = "NRO NACP version does not match manifest";
        emit(InstallPhase::Failed, 0, lm.size);
        return res;
    }

    res.verifyMs = nowMs() - verStart;

    // Last safe cancellation checkpoint BEFORE mutating the installed launcher binary!
    if (cancel && cancel->load()) {
        fs_.removeFile(tmpPath);
        res.error = UpdateError::Cancelled;
        res.detail = errorLabel(res.error);
        emit(InstallPhase::Cancelled, 0, lm.size);
        return res;
    }

    // 5. Create and verify backup of the current executable (never remove existing valid backup
    //    until the new backup copy is flushed and SHA-256 verified!)
    emit(InstallPhase::BackingUp, lm.size, lm.size);
    const uint64_t instStart = nowMs();

    std::string origSha;
    uint64_t origBytes = 0;
    if (fs_.hashFileSha256(cfg_.selfNroPath, origSha, origBytes) != install::FsError::Ok ||
        origBytes < kMinNroBytes) {
        fs_.removeFile(tmpPath);
        res.error = UpdateError::BackupFailed;
        res.detail = "Unable to read current launcher for backup";
        emit(InstallPhase::Failed, 0, lm.size);
        return res;
    }

    if (fs_.exists(bakTmpPath)) fs_.removeFile(bakTmpPath);
    if (fs_.copyFileAndSync(cfg_.selfNroPath, bakTmpPath) != install::FsError::Ok) {
        fs_.removeFile(bakTmpPath);
        fs_.removeFile(tmpPath);
        res.error = UpdateError::BackupFailed;
        res.detail = errorLabel(res.error);
        emit(InstallPhase::Failed, 0, lm.size);
        return res;
    }

    std::string bakSha;
    uint64_t bakBytes = 0;
    if (fs_.hashFileSha256(bakTmpPath, bakSha, bakBytes) != install::FsError::Ok ||
        bakBytes != origBytes || bakSha != origSha) {
        fs_.removeFile(bakTmpPath);
        fs_.removeFile(tmpPath);
        res.error = UpdateError::BackupFailed;
        res.detail = "Backup SHA-256 verification failed";
        emit(InstallPhase::Failed, 0, lm.size);
        return res;
    }

    // Replace previous backup with freshly verified backup
    if (fs_.exists(bakPath)) {
        if (fs_.removeFile(bakPath) != install::FsError::Ok) {
            fs_.removeFile(bakTmpPath);
            fs_.removeFile(tmpPath);
            res.error = UpdateError::BackupFailed;
            res.detail = "Unable to rotate previous backup";
            emit(InstallPhase::Failed, 0, lm.size);
            return res;
        }
    }
    if (fs_.renameFile(bakTmpPath, bakPath) != install::FsError::Ok) {
        fs_.removeFile(bakTmpPath);
        fs_.removeFile(tmpPath);
        res.error = UpdateError::BackupFailed;
        res.detail = "Unable to finalize verified backup";
        emit(InstallPhase::Failed, 0, lm.size);
        return res;
    }
    fs_.writeSmallTextAndSync(bakShaFile, origSha + "\n");

    // 6. Replace running executable with verified new binary + post-install verification + rollback
    emit(InstallPhase::Installing, lm.size, lm.size);

    auto rollbackFromBackup = [&]() -> bool {
        if (fs_.exists(cfg_.selfNroPath)) fs_.removeFile(cfg_.selfNroPath);
        if (fs_.copyFileAndSync(bakPath, cfg_.selfNroPath) != install::FsError::Ok) {
            return false;
        }
        std::string rbSha;
        uint64_t rbBytes = 0;
        return fs_.hashFileSha256(cfg_.selfNroPath, rbSha, rbBytes) == install::FsError::Ok &&
               rbBytes == origBytes && rbSha == origSha;
    };

    if (fs_.removeFile(cfg_.selfNroPath) != install::FsError::Ok) {
        fs_.removeFile(tmpPath);
        res.error = UpdateError::ReplaceFailedPreserved;
        res.detail = errorLabel(res.error);
        res.backupPath = bakPath;
        res.backupSha256 = origSha;
        emit(InstallPhase::Failed, 0, lm.size);
        return res;
    }

    if (fs_.renameFile(tmpPath, cfg_.selfNroPath) != install::FsError::Ok) {
        fs_.removeFile(tmpPath);
        res.backupPath = bakPath;
        res.backupSha256 = origSha;
        if (rollbackFromBackup()) {
            res.rolledBack = true;
            res.error = UpdateError::ReplaceFailedRolledBack;
        } else {
            res.error = UpdateError::ReplaceFailedNeedsRecovery;
        }
        res.detail = errorLabel(res.error);
        emit(InstallPhase::Failed, 0, lm.size);
        return res;
    }

    // 7. Post-install verification of the installed binary on storage
    std::string finalSha;
    uint64_t finalBytes = 0;
    if (fs_.hashFileSha256(cfg_.selfNroPath, finalSha, finalBytes) != install::FsError::Ok ||
        finalBytes != lm.size || toLowerHex(finalSha) != lm.sha256) {
        res.backupPath = bakPath;
        res.backupSha256 = origSha;
        if (rollbackFromBackup()) {
            res.rolledBack = true;
            res.error = UpdateError::ReplaceFailedRolledBack;
        } else {
            res.error = UpdateError::ReplaceFailedNeedsRecovery;
        }
        res.detail = errorLabel(res.error);
        emit(InstallPhase::Failed, 0, lm.size);
        return res;
    }

    res.installMs = nowMs() - instStart;
    res.ok = true;
    res.restartReady = true;
    res.error = UpdateError::None;
    res.installedVersion = lm.version;
    res.installedSha256 = lm.sha256;
    res.backupPath = bakPath;
    res.backupSha256 = origSha;
    res.detail = "Update installed & SHA-256 verified. Restart to launch.";
    emit(InstallPhase::Completed, lm.size, lm.size);
    return res;
}

} // namespace update
