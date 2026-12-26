#pragma once
#include "install/filesystem.hpp"
#include "install/paths.hpp"
#include "songs/pak_metadata.hpp"
#include "songs/zip_extract.hpp"
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace songs {

inline constexpr const char *kDlcRelativePath = "0000000000000000/415607F7/00000002";
inline constexpr const char *kCatalogCacheDir = "_gh3ns_catalog_cache";
inline constexpr const char *kTransferTempDir = ".gh3ns_transfer_tmp";

enum class SongError {
    Ok,
    InvalidRoot,
    UnsafePath,
    NotFound,
    ProtectedDirectory,
    NotAPackage,
    IoError,
    PartialDelete,
    InvalidArchive,
    InvalidPackageStructure,
    DuplicatePackage,
    DuplicateSongId,
    InsufficientSpace,
    SizeLimitExceeded,
};

struct SongEntry {
    std::string dirName;
    std::string packagePath;
    std::string dlName;
    std::string songId;
    uint32_t songChecksum = 0;
    std::string title;
    std::string artist;
    std::string year;
    bool hasTitle = false;
    bool hasArtist = false;
    bool hasYear = false;
    bool hasMetadata = false;
    bool hasChart = false;
    bool hasAudio = false;
    uint64_t sizeBytes = 0;
    unsigned fileCount = 0;
};

struct LibraryResult {
    SongError error = SongError::Ok;
    std::string dlcRoot;
    std::vector<SongEntry> songs;
    uint64_t totalSizeBytes = 0;
    unsigned skippedDirs = 0;
};

struct DeleteResult {
    SongError error = SongError::Ok;
    std::string dirName;
    unsigned filesDeleted = 0;
    unsigned filesRemaining = 0;
    bool dirRemoved = false;
};

struct InstallSongResult {
    SongError error = SongError::Ok;
    SongEntry installed;
    uint64_t archiveBytes = 0;
    uint64_t extractedBytes = 0;
    unsigned filesInstalled = 0;
    std::string detail;
};

// Minimal write-capable filesystem abstraction for custom songs (enables fault-injected host tests).
struct SongFs {
    virtual ~SongFs() = default;
    virtual install::StatInfo stat(const std::string &path) const = 0;
    virtual install::FsError listDir(const std::string &path,
                                     std::vector<install::DirEntry> &out,
                                     size_t maxEntries) const = 0;
    virtual install::FsError readFile(const std::string &path, size_t maxBytes,
                                      std::vector<uint8_t> &out) const = 0;
    virtual install::FsError freeSpace(const std::string &path, uint64_t &outBytes) const = 0;
    virtual install::FsError makeDir(const std::string &path) = 0;
    virtual install::FsError removeFile(const std::string &path) = 0;
    virtual install::FsError removeEmptyDir(const std::string &path) = 0;
    virtual install::FsError renamePath(const std::string &from, const std::string &to) = 0;
};

class PosixSongFs final : public SongFs {
  public:
    install::StatInfo stat(const std::string &path) const override { return ro_.stat(path); }
    install::FsError listDir(const std::string &path, std::vector<install::DirEntry> &out,
                             size_t maxEntries) const override {
        return ro_.listDir(path, out, maxEntries);
    }
    install::FsError readFile(const std::string &path, size_t maxBytes,
                              std::vector<uint8_t> &out) const override;
    install::FsError freeSpace(const std::string &path, uint64_t &outBytes) const override {
        return ro_.freeSpace(path, outBytes);
    }
    install::FsError makeDir(const std::string &path) override;
    install::FsError removeFile(const std::string &path) override;
    install::FsError removeEmptyDir(const std::string &path) override;
    install::FsError renamePath(const std::string &from, const std::string &to) override;

  private:
    install::PosixReadOnlyFs ro_;
};

class SongManager {
  public:
    explicit SongManager(SongFs &fs, std::string userRoot = "sdmc:/switch/gh3-nx/gh3");

    void setUserRoot(std::string userRoot) { userRoot_ = std::move(userRoot); }
    const std::string &userRoot() const { return userRoot_; }
    bool resolveDlcRoot(std::string &out) const;
    bool resolveTempRoot(std::string &out) const;

    LibraryResult listSongs() const;
    DeleteResult deleteSong(const std::string &dirName);
    InstallSongResult validateAndInstallZip(const std::string &zipPath,
                                            const ZipLimits &limits = ZipLimits{});
    void cleanupTempDir();

    static bool isDlBasePakName(std::string_view lowerName);
    static bool isDlTextPakName(std::string_view lowerName);
    static bool isSafePackageFilename(std::string_view name);
    static std::string toLowerAscii(std::string_view s);
    static const char *errorLabel(SongError err);

  private:
    bool ensureDirChain(const std::string &root, std::string_view relPath);
    void removeTreeUnderRoot(const std::string &allowedRoot, const std::string &dirPath);

    SongFs &fs_;
    std::string userRoot_;
};

} // namespace songs
