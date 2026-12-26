#include "songs/manager.hpp"
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

namespace songs {
namespace {

constexpr size_t kMaxSongDirs = 512;
constexpr size_t kMaxFilesPerPackage = 64;
constexpr size_t kMaxTextPakBytes = 512u * 1024u;
constexpr size_t kMinSongPakHeaderRead = 4096u;
constexpr uint64_t kFreeSpaceSafetyBytes = 8ull * 1024ull * 1024ull;

bool endsWith(std::string_view s, std::string_view suffix) {
    return s.size() >= suffix.size() &&
           s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool isValidPackageDirName(std::string_view name) {
    if (name.empty() || name.size() > 64) return false;
    if (name.front() == '.' || name == kCatalogCacheDir || name == kTransferTempDir) return false;
    if (!install::isValidSegment(name)) return false;
    for (unsigned char c : name) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                  c == '_' || c == '-';
        if (!ok) return false;
    }
    return true;
}

std::string sanitizePackageDirName(std::string_view raw) {
    std::string out;
    out.reserve(std::min<size_t>(raw.size(), 48));
    for (unsigned char c : raw) {
        if (out.size() >= 48) break;
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-') {
            out.push_back(static_cast<char>(c));
        } else if (c >= 'A' && c <= 'Z') {
            out.push_back(static_cast<char>(c - 'A' + 'a'));
        }
    }
    while (!out.empty() && (out.front() == '.' || out.front() == '-')) out.erase(out.begin());
    if (out == kCatalogCacheDir || out == kTransferTempDir) out.clear();
    return out;
}

SongError mapZipError(ZipError ze) {
    switch (ze) {
    case ZipError::Ok: return SongError::Ok;
    case ZipError::UnsafePath: return SongError::UnsafePath;
    case ZipError::SizeLimitExceeded: return SongError::SizeLimitExceeded;
    case ZipError::WriteError: return SongError::IoError;
    default: return SongError::InvalidArchive;
    }
}

} // namespace

install::FsError PosixSongFs::readFile(const std::string &path, size_t maxBytes,
                                       std::vector<uint8_t> &out) const {
    out.clear();
    auto st = ro_.stat(path);
    if (st.error != install::FsError::Ok) return st.error;
    if (!st.isFile) return install::FsError::NotFile;
    if (st.size > maxBytes) return install::FsError::IoError;
    std::unique_ptr<install::ReadHandle> h;
    auto oe = ro_.openRead(path, h);
    if (oe != install::FsError::Ok) return oe;
    out.resize(static_cast<size_t>(st.size));
    size_t got = 0;
    while (got < out.size()) {
        size_t chunk = 0;
        auto re = h->read(out.data() + got, out.size() - got, chunk);
        if (re != install::FsError::Ok) {
            out.clear();
            return re;
        }
        if (chunk == 0) break;
        got += chunk;
    }
    out.resize(got);
    return install::FsError::Ok;
}

install::FsError PosixSongFs::makeDir(const std::string &path) {
    if (::mkdir(path.c_str(), 0755) == 0) return install::FsError::Ok;
    if (errno == EEXIST) {
        auto st = ro_.stat(path);
        return (st.error == install::FsError::Ok && st.isDir) ? install::FsError::Ok
                                                              : install::FsError::NotDir;
    }
    return install::PosixReadOnlyFs::mapErrno(errno);
}

install::FsError PosixSongFs::removeFile(const std::string &path) {
    if (::unlink(path.c_str()) == 0) return install::FsError::Ok;
    return install::PosixReadOnlyFs::mapErrno(errno);
}

install::FsError PosixSongFs::removeEmptyDir(const std::string &path) {
    if (::rmdir(path.c_str()) == 0) return install::FsError::Ok;
    return install::PosixReadOnlyFs::mapErrno(errno);
}

install::FsError PosixSongFs::renamePath(const std::string &from, const std::string &to) {
    if (::rename(from.c_str(), to.c_str()) == 0) return install::FsError::Ok;
    return install::PosixReadOnlyFs::mapErrno(errno);
}

SongManager::SongManager(SongFs &fs, std::string userRoot)
    : fs_(fs), userRoot_(std::move(userRoot)) {}

std::string SongManager::toLowerAscii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

bool SongManager::isDlBasePakName(std::string_view lowerName) {
    constexpr std::string_view suffix = ".pak.xen";
    if (lowerName.size() <= 2 + suffix.size()) return false;
    if (lowerName.compare(0, 2, "dl") != 0 || !endsWith(lowerName, suffix)) return false;
    for (size_t i = 2; i < lowerName.size() - suffix.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(lowerName[i]))) return false;
    }
    return true;
}

bool SongManager::isDlTextPakName(std::string_view lowerName) {
    constexpr std::string_view suffix = "_text.pak.xen";
    if (lowerName.size() <= 2 + suffix.size()) return false;
    if (lowerName.compare(0, 2, "dl") != 0 || !endsWith(lowerName, suffix)) return false;
    for (size_t i = 2; i < lowerName.size() - suffix.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(lowerName[i]))) return false;
    }
    return true;
}

bool SongManager::isSafePackageFilename(std::string_view name) {
    if (name.empty() || name.size() > 96 || name.front() == '.') return false;
    if (!install::isValidSegment(name)) return false;
    for (unsigned char c : name) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                  c == '_' || c == '-' || c == '.';
        if (!ok) return false;
    }
    std::string lo = toLowerAscii(name);
    return endsWith(lo, ".xen");
}

const char *SongManager::errorLabel(SongError err) {
    switch (err) {
    case SongError::Ok: return "OK";
    case SongError::InvalidRoot: return "Invalid installation path";
    case SongError::UnsafePath: return "Unsafe or invalid path rejected";
    case SongError::NotFound: return "Song package not found";
    case SongError::ProtectedDirectory: return "Protected directory cannot be modified";
    case SongError::NotAPackage: return "Directory is not a valid song package";
    case SongError::IoError: return "Storage read/write error";
    case SongError::PartialDelete: return "Partial deletion error; check storage";
    case SongError::InvalidArchive: return "Invalid or corrupted ZIP archive";
    case SongError::InvalidPackageStructure: return "Incomplete or invalid GH3 song package";
    case SongError::DuplicatePackage: return "Song folder already exists (not overwritten)";
    case SongError::DuplicateSongId: return "Duplicate song ID or DLC ID already installed";
    case SongError::InsufficientSpace: return "Insufficient free SD card space";
    case SongError::SizeLimitExceeded: return "Package exceeds maximum allowed size";
    }
    return "Unknown song error";
}

bool SongManager::resolveDlcRoot(std::string &out) const {
    return install::joinUnderRoot(userRoot_, kDlcRelativePath, out);
}

bool SongManager::resolveTempRoot(std::string &out) const {
    return install::joinUnderRoot(userRoot_, kTransferTempDir, out);
}

bool SongManager::ensureDirChain(const std::string &root, std::string_view relPath) {
    if (!install::isValidRootPath(root) || !install::isValidRelativePath(relPath)) return false;
    auto rst = fs_.stat(root);
    if (rst.error != install::FsError::Ok || !rst.isDir) {
        if (fs_.makeDir(root) != install::FsError::Ok) return false;
    }
    std::string cur = install::normalizeRootPath(root);
    size_t pos = 0;
    while (pos < relPath.size()) {
        size_t slash = relPath.find('/', pos);
        std::string_view seg =
            (slash == std::string_view::npos) ? relPath.substr(pos) : relPath.substr(pos, slash - pos);
        std::string next;
        if (!install::joinUnderRoot(cur, seg, next)) return false;
        if (fs_.makeDir(next) != install::FsError::Ok) return false;
        cur = std::move(next);
        if (slash == std::string_view::npos) break;
        pos = slash + 1;
    }
    return true;
}

void SongManager::removeTreeUnderRoot(const std::string &allowedRoot, const std::string &dirPath) {
    if (!install::isContainedInRoot(allowedRoot, dirPath) || dirPath == allowedRoot) return;
    auto st = fs_.stat(dirPath);
    if (st.error != install::FsError::Ok || st.isSymlink) return;
    if (st.isFile) {
        fs_.removeFile(dirPath);
        return;
    }
    if (!st.isDir) return;
    std::vector<install::DirEntry> entries;
    if (fs_.listDir(dirPath, entries, 256) == install::FsError::Ok) {
        for (const auto &e : entries) {
            if (e.isSymlink || !install::isValidSegment(e.name)) continue;
            std::string child;
            if (!install::joinUnderRoot(dirPath, e.name, child)) continue;
            if (e.isDir) {
                removeTreeUnderRoot(allowedRoot, child);
            } else {
                fs_.removeFile(child);
            }
        }
    }
    fs_.removeEmptyDir(dirPath);
}

void SongManager::cleanupTempDir() {
    std::string tmpRoot;
    if (!resolveTempRoot(tmpRoot)) return;
    std::vector<install::DirEntry> entries;
    if (fs_.listDir(tmpRoot, entries, 256) == install::FsError::Ok) {
        for (const auto &e : entries) {
            if (e.isSymlink || !install::isValidSegment(e.name)) continue;
            std::string child;
            if (!install::joinUnderRoot(tmpRoot, e.name, child)) continue;
            removeTreeUnderRoot(tmpRoot, child);
        }
    }
    fs_.removeEmptyDir(tmpRoot);
}

LibraryResult SongManager::listSongs() const {
    LibraryResult res;
    if (!resolveDlcRoot(res.dlcRoot)) {
        res.error = SongError::InvalidRoot;
        return res;
    }
    auto rootSt = fs_.stat(res.dlcRoot);
    if (rootSt.error == install::FsError::NotFound) {
        res.error = SongError::Ok;
        return res;
    }
    if (rootSt.error != install::FsError::Ok || !rootSt.isDir) {
        res.error = SongError::IoError;
        return res;
    }

    std::vector<install::DirEntry> dirs;
    auto le = fs_.listDir(res.dlcRoot, dirs, kMaxSongDirs);
    if (le != install::FsError::Ok) {
        res.error = SongError::IoError;
        return res;
    }

    for (const auto &de : dirs) {
        if (!de.isDir || de.isSymlink) continue;
        if (de.name == kCatalogCacheDir || de.name.empty() || de.name.front() == '.') continue;
        std::string pkgDir;
        if (!install::joinUnderRoot(res.dlcRoot, de.name, pkgDir)) {
            ++res.skippedDirs;
            continue;
        }
        std::vector<install::DirEntry> files;
        if (fs_.listDir(pkgDir, files, kMaxFilesPerPackage) != install::FsError::Ok) {
            ++res.skippedDirs;
            continue;
        }

        std::string textPakPath;
        std::string dlName;
        bool hasBasePak = false;
        bool hasChart = false;
        bool hasFsb = false;
        bool hasDat = false;
        uint64_t pkgBytes = 0;
        unsigned fileCount = 0;

        for (const auto &fe : files) {
            if (!fe.isFile || fe.isSymlink) continue;
            std::string fpath;
            if (!install::joinUnderRoot(pkgDir, fe.name, fpath)) continue;
            auto fst = fs_.stat(fpath);
            if (fst.error != install::FsError::Ok || !fst.isFile) continue;
            pkgBytes += fst.size;
            ++fileCount;

            std::string lo = toLowerAscii(fe.name);
            if (isDlTextPakName(lo)) {
                textPakPath = fpath;
                dlName = lo.substr(0, lo.size() - std::strlen("_text.pak.xen"));
            } else if (isDlBasePakName(lo)) {
                hasBasePak = true;
                if (dlName.empty()) {
                    dlName = lo.substr(0, lo.size() - std::strlen(".pak.xen"));
                }
            } else if (endsWith(lo, "_song.pak.xen")) {
                hasChart = true;
            } else if (endsWith(lo, ".fsb.xen")) {
                hasFsb = true;
            } else if (endsWith(lo, ".dat.xen")) {
                hasDat = true;
            }
        }

        // Match GH3 SyncCatalog discovery: a package must contain dl<digits>_text.pak.xen
        if (textPakPath.empty() && !hasBasePak) {
            ++res.skippedDirs;
            continue;
        }

        SongEntry entry;
        entry.dirName = de.name;
        entry.packagePath = pkgDir;
        entry.dlName = dlName;
        entry.sizeBytes = pkgBytes;
        entry.fileCount = fileCount;
        entry.hasChart = hasChart;
        entry.hasAudio = hasFsb && hasDat;

        if (!textPakPath.empty()) {
            std::vector<uint8_t> pakBytes;
            if (fs_.readFile(textPakPath, kMaxTextPakBytes, pakBytes) == install::FsError::Ok) {
                auto meta = parseSongMetadataFromPak(pakBytes.data(), pakBytes.size());
                if (meta.valid) {
                    entry.hasMetadata = true;
                    entry.songChecksum = meta.songChecksum;
                    entry.songId = meta.songId;
                    entry.hasTitle = meta.hasTitle;
                    entry.hasArtist = meta.hasArtist;
                    entry.hasYear = meta.hasYear;
                    if (meta.hasTitle) entry.title = meta.title;
                    if (meta.hasArtist) entry.artist = meta.artist;
                    if (meta.hasYear) entry.year = meta.year;
                }
            }
        }
        if (entry.songId.empty()) entry.songId = entry.dirName;
        if (entry.title.empty()) entry.title = "Unknown Title";
        if (entry.artist.empty()) entry.artist = "Unknown Artist";

        res.totalSizeBytes += entry.sizeBytes;
        res.songs.push_back(std::move(entry));
    }

    std::sort(res.songs.begin(), res.songs.end(), [](const SongEntry &a, const SongEntry &b) {
        std::string la = toLowerAscii(a.title);
        std::string lb = toLowerAscii(b.title);
        if (la != lb) return la < lb;
        return a.dirName < b.dirName;
    });
    return res;
}

DeleteResult SongManager::deleteSong(const std::string &dirName) {
    DeleteResult res;
    res.dirName = dirName;

    std::string dlcRoot;
    if (!resolveDlcRoot(dlcRoot)) {
        res.error = SongError::InvalidRoot;
        return res;
    }
    if (dirName == kCatalogCacheDir || dirName == kTransferTempDir) {
        res.error = SongError::ProtectedDirectory;
        return res;
    }
    if (!isValidPackageDirName(dirName)) {
        res.error = SongError::UnsafePath;
        return res;
    }

    std::string pkgDir;
    if (!install::joinUnderRoot(dlcRoot, dirName, pkgDir) ||
        !install::isContainedInRoot(dlcRoot, pkgDir) || pkgDir == dlcRoot) {
        res.error = SongError::UnsafePath;
        return res;
    }

    auto st = fs_.stat(pkgDir);
    if (st.error == install::FsError::NotFound) {
        res.error = SongError::NotFound;
        return res;
    }
    if (st.error == install::FsError::SymlinkRejected || st.isSymlink) {
        res.error = SongError::UnsafePath;
        return res;
    }
    if (st.error != install::FsError::Ok || !st.isDir) {
        res.error = SongError::NotAPackage;
        return res;
    }

    std::vector<install::DirEntry> entries;
    if (fs_.listDir(pkgDir, entries, kMaxFilesPerPackage + 1) != install::FsError::Ok) {
        res.error = SongError::IoError;
        return res;
    }

    bool hasPkgMarker = false;
    std::vector<std::string> filesToDelete;
    for (const auto &fe : entries) {
        if (fe.isSymlink || fe.isDir || !fe.isFile) {
            // Refuse deleting directories with unexpected nested folders or symlinks
            res.error = SongError::UnsafePath;
            return res;
        }
        std::string fpath;
        if (!install::joinUnderRoot(pkgDir, fe.name, fpath) ||
            !install::isContainedInRoot(pkgDir, fpath)) {
            res.error = SongError::UnsafePath;
            return res;
        }
        std::string lo = toLowerAscii(fe.name);
        if (isDlTextPakName(lo) || isDlBasePakName(lo)) hasPkgMarker = true;
        filesToDelete.push_back(std::move(fpath));
    }

    if (!hasPkgMarker) {
        res.error = SongError::NotAPackage;
        return res;
    }

    unsigned failed = 0;
    for (const auto &fp : filesToDelete) {
        if (fs_.removeFile(fp) == install::FsError::Ok) {
            ++res.filesDeleted;
        } else {
            ++failed;
        }
    }
    res.filesRemaining = failed;
    if (failed > 0) {
        res.error = (res.filesDeleted > 0) ? SongError::PartialDelete : SongError::IoError;
        return res;
    }

    if (fs_.removeEmptyDir(pkgDir) != install::FsError::Ok) {
        res.error = SongError::PartialDelete;
        return res;
    }
    res.dirRemoved = true;
    res.error = SongError::Ok;
    return res;
}

InstallSongResult SongManager::validateAndInstallZip(const std::string &zipPath,
                                                     const ZipLimits &limits) {
    InstallSongResult res;
    std::string dlcRoot, tmpRoot;
    if (!resolveDlcRoot(dlcRoot) || !resolveTempRoot(tmpRoot)) {
        res.error = SongError::InvalidRoot;
        res.detail = errorLabel(res.error);
        return res;
    }

    auto zinfo = inspectZipFile(zipPath, limits);
    if (zinfo.error != ZipError::Ok) {
        res.error = mapZipError(zinfo.error);
        res.detail = errorLabel(res.error);
        return res;
    }
    res.archiveBytes = zinfo.archiveBytes;
    res.extractedBytes = zinfo.totalUncompressedBytes;

    // Verify sufficient SD card free space before extracting a single byte
    uint64_t freeBytes = 0;
    if (fs_.freeSpace(userRoot_, freeBytes) == install::FsError::Ok) {
        if (freeBytes < zinfo.totalUncompressedBytes + kFreeSpaceSafetyBytes) {
            res.error = SongError::InsufficientSpace;
            res.detail = errorLabel(res.error);
            return res;
        }
    }

    // Validate uniform structure: either all entries are flat "<file>" or all share one "<topDir>/<file>"
    std::string sharedTopDir;
    bool sawTopDir = false;
    bool sawFlat = false;
    struct PlannedFile {
        const ZipEntryInfo *entry = nullptr;
        std::string filename;
    };
    std::vector<PlannedFile> planned;
    planned.reserve(zinfo.entries.size());

    for (const auto &e : zinfo.entries) {
        size_t slash = e.normalizedPath.find('/');
        std::string fname;
        if (slash == std::string::npos) {
            sawFlat = true;
            fname = e.normalizedPath;
        } else {
            std::string top = e.normalizedPath.substr(0, slash);
            fname = e.normalizedPath.substr(slash + 1);
            if (!sawTopDir) {
                sharedTopDir = top;
                sawTopDir = true;
            } else if (sharedTopDir != top) {
                res.error = SongError::InvalidPackageStructure;
                res.detail = "ZIP must contain a single song package";
                return res;
            }
        }
        if (!isSafePackageFilename(fname)) {
            res.error = SongError::UnsafePath;
            res.detail = "Invalid filename in package";
            return res;
        }
        // Reject duplicate filenames inside ZIP
        std::string loNew = toLowerAscii(fname);
        for (const auto &p : planned) {
            if (toLowerAscii(p.filename) == loNew) {
                res.error = SongError::InvalidPackageStructure;
                res.detail = "Duplicate file entry inside ZIP";
                return res;
            }
        }
        planned.push_back(PlannedFile{&e, std::move(fname)});
    }
    if (sawFlat && sawTopDir) {
        res.error = SongError::InvalidPackageStructure;
        res.detail = "Mixed root and subfolder entries in ZIP";
        return res;
    }

    // Check required GH3 custom song files before extraction
    std::string textPakFile, basePakFile, songPakFile, fsbFile, datFile;
    std::string dlName;
    for (const auto &p : planned) {
        std::string lo = toLowerAscii(p.filename);
        if (isDlTextPakName(lo)) {
            if (!textPakFile.empty()) {
                res.error = SongError::InvalidPackageStructure;
                res.detail = "Multiple catalog text PAK files in package";
                return res;
            }
            textPakFile = p.filename;
            dlName = lo.substr(0, lo.size() - std::strlen("_text.pak.xen"));
        } else if (isDlBasePakName(lo)) {
            basePakFile = p.filename;
        } else if (endsWith(lo, "_song.pak.xen")) {
            songPakFile = p.filename;
        } else if (endsWith(lo, ".fsb.xen")) {
            fsbFile = p.filename;
        } else if (endsWith(lo, ".dat.xen")) {
            datFile = p.filename;
        }
    }
    if (textPakFile.empty() || basePakFile.empty() || songPakFile.empty() ||
        fsbFile.empty() || datFile.empty()) {
        res.error = SongError::InvalidPackageStructure;
        res.detail = "Missing required GH3 song files (.pak.xen / .fsb.xen / .dat.xen)";
        return res;
    }
    if (toLowerAscii(basePakFile) != dlName + ".pak.xen") {
        res.error = SongError::InvalidPackageStructure;
        res.detail = "Mismatched dl<N> script and text PAK filenames";
        return res;
    }

    // Prepare isolated staging directory outside 00000002/ so GH3 never scans incomplete data
    if (!ensureDirChain(userRoot_, kTransferTempDir)) {
        res.error = SongError::IoError;
        res.detail = "Cannot create temporary staging folder";
        return res;
    }
    std::string stageDir;
    if (!install::joinUnderRoot(tmpRoot, "stage_pkg", stageDir)) {
        res.error = SongError::UnsafePath;
        res.detail = errorLabel(res.error);
        return res;
    }
    removeTreeUnderRoot(tmpRoot, stageDir);
    if (fs_.makeDir(stageDir) != install::FsError::Ok) {
        res.error = SongError::IoError;
        res.detail = "Cannot prepare staging folder";
        return res;
    }

    auto failAndClean = [&](SongError err, std::string msg) -> InstallSongResult {
        removeTreeUnderRoot(tmpRoot, stageDir);
        res.error = err;
        res.detail = std::move(msg);
        return res;
    };

    // Extract every file into stageDir with CRC-32 + size enforcement
    uint64_t totalExtracted = 0;
    for (const auto &p : planned) {
        std::string dst;
        if (!install::joinUnderRoot(stageDir, p.filename, dst)) {
            return failAndClean(SongError::UnsafePath, "Unsafe staging filename");
        }
        auto ze = extractZipEntryToFile(zipPath, *p.entry, dst, limits);
        if (ze != ZipError::Ok) {
            return failAndClean(mapZipError(ze), errorLabel(mapZipError(ze)));
        }
        totalExtracted += p.entry->uncompSize;
    }

    // Validate extracted binary headers: text PAK QB metadata + base PAK + song PAK + non-empty audio
    std::string stagedTextPak, stagedBasePak, stagedSongPak, stagedFsb, stagedDat;
    install::joinUnderRoot(stageDir, textPakFile, stagedTextPak);
    install::joinUnderRoot(stageDir, basePakFile, stagedBasePak);
    install::joinUnderRoot(stageDir, songPakFile, stagedSongPak);
    install::joinUnderRoot(stageDir, fsbFile, stagedFsb);
    install::joinUnderRoot(stageDir, datFile, stagedDat);

    std::vector<uint8_t> textBytes, baseBytes, songBytes;
    if (fs_.readFile(stagedTextPak, kMaxTextPakBytes, textBytes) != install::FsError::Ok) {
        return failAndClean(SongError::InvalidPackageStructure, "Cannot read text PAK");
    }
    auto meta = parseSongMetadataFromPak(textBytes.data(), textBytes.size());
    if (!meta.valid) {
        return failAndClean(SongError::InvalidPackageStructure, "Invalid GH3 catalog metadata PAK");
    }
    if (fs_.readFile(stagedBasePak, kMaxTextPakBytes, baseBytes) != install::FsError::Ok ||
        !isValidPakContainer(baseBytes.data(), baseBytes.size())) {
        return failAndClean(SongError::InvalidPackageStructure, "Invalid GH3 script PAK");
    }
    auto songSt = fs_.stat(stagedSongPak);
    auto fsbSt = fs_.stat(stagedFsb);
    auto datSt = fs_.stat(stagedDat);
    if (songSt.error != install::FsError::Ok || songSt.size < 64 ||
        fsbSt.error != install::FsError::Ok || fsbSt.size < 32 ||
        datSt.error != install::FsError::Ok || datSt.size < 16) {
        return failAndClean(SongError::InvalidPackageStructure, "Corrupted or empty chart/audio file");
    }
    // Validate song PAK header (read first 4 KiB header or whole file if small)
    if (songSt.size <= 4u * 1024u * 1024u) {
        if (fs_.readFile(stagedSongPak, static_cast<size_t>(songSt.size), songBytes) !=
                install::FsError::Ok ||
            !isValidPakContainer(songBytes.data(), songBytes.size())) {
            return failAndClean(SongError::InvalidPackageStructure, "Invalid GH3 chart PAK");
        }
    } else if (songSt.size < kMinSongPakHeaderRead) {
        return failAndClean(SongError::InvalidPackageStructure, "Invalid GH3 chart PAK");
    }

    // Derive final sanitized package folder name
    std::string targetDirName = sanitizePackageDirName(meta.songId);
    if (targetDirName.empty() && sawTopDir) {
        targetDirName = sanitizePackageDirName(sharedTopDir);
    }
    if (!isValidPackageDirName(targetDirName)) {
        return failAndClean(SongError::UnsafePath, "Invalid song package identifier");
    }

    // Ensure DLC directory chain exists (0000000000000000/415607F7/00000002)
    if (!ensureDirChain(userRoot_, kDlcRelativePath)) {
        return failAndClean(SongError::IoError, "Cannot create custom songs directory");
    }

    // Duplicate detection — NEVER overwrite an existing package or colliding song/dl ID
    std::string finalPkgDir;
    if (!install::joinUnderRoot(dlcRoot, targetDirName, finalPkgDir)) {
        return failAndClean(SongError::UnsafePath, "Unsafe destination path");
    }
    auto existingDir = fs_.stat(finalPkgDir);
    if (existingDir.error != install::FsError::NotFound) {
        return failAndClean(SongError::DuplicatePackage,
                            "Package folder '" + targetDirName + "' already exists");
    }

    auto currentLib = listSongs();
    if (currentLib.error == SongError::Ok) {
        std::string loId = toLowerAscii(meta.songId);
        for (const auto &ex : currentLib.songs) {
            if (toLowerAscii(ex.dirName) == toLowerAscii(targetDirName)) {
                return failAndClean(SongError::DuplicatePackage,
                                    "Package '" + targetDirName + "' already installed");
            }
            if ((!loId.empty() && toLowerAscii(ex.songId) == loId) ||
                (meta.songChecksum != 0 && ex.songChecksum == meta.songChecksum) ||
                (!dlName.empty() && toLowerAscii(ex.dlName) == dlName)) {
                return failAndClean(SongError::DuplicateSongId,
                                    "Song ID or DLC ID already installed (" + ex.title + ")");
            }
        }
    }

    // Atomic installation: rename staged directory into 00000002/<targetDirName>
    if (fs_.renamePath(stageDir, finalPkgDir) != install::FsError::Ok) {
        return failAndClean(SongError::IoError, "Failed to install validated song package");
    }

    res.error = SongError::Ok;
    res.filesInstalled = static_cast<unsigned>(planned.size());
    res.extractedBytes = totalExtracted;
    res.installed.dirName = targetDirName;
    res.installed.packagePath = finalPkgDir;
    res.installed.dlName = dlName;
    res.installed.songId = meta.songId.empty() ? targetDirName : meta.songId;
    res.installed.songChecksum = meta.songChecksum;
    res.installed.title = meta.hasTitle ? meta.title : "Unknown Title";
    res.installed.artist = meta.hasArtist ? meta.artist : "Unknown Artist";
    res.installed.year = meta.year;
    res.installed.hasTitle = meta.hasTitle;
    res.installed.hasArtist = meta.hasArtist;
    res.installed.hasYear = meta.hasYear;
    res.installed.hasMetadata = true;
    res.installed.hasChart = true;
    res.installed.hasAudio = true;
    res.installed.sizeBytes = totalExtracted;
    res.installed.fileCount = res.filesInstalled;
    res.detail = "Installed " + res.installed.title;
    return res;
}

} // namespace songs
