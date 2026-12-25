#pragma once
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <vector>

#ifdef __SWITCH__
#include <switch.h>
#endif

namespace install {

enum class FsError {
    Ok,
    NotFound,
    PermissionDenied,
    IoError,
    InvalidPath,
    NotFile,
    NotDir,
    SymlinkRejected,
};

struct StatInfo {
    FsError error = FsError::Ok;
    bool isFile = false;
    bool isDir = false;
    bool isSymlink = false;
    uint64_t size = 0;
};

struct DirEntry {
    std::string name;
    bool isDir = false;
    bool isFile = false;
    bool isSymlink = false;
};

// Strictly read-only file handle interface.
struct ReadHandle {
    virtual ~ReadHandle() = default;
    virtual FsError read(uint8_t* dst, size_t maxBytes, size_t& outRead) = 0;
    virtual FsError seek(uint64_t offset) = 0;
};

// Strictly read-only filesystem interface shared by host and Switch.
struct ReadOnlyFs {
    virtual ~ReadOnlyFs() = default;
    virtual StatInfo stat(const std::string& path) const = 0;
    virtual FsError listDir(const std::string& path,
                            std::vector<DirEntry>& out,
                            size_t maxEntries) const = 0;
    virtual FsError openRead(const std::string& path, std::unique_ptr<ReadHandle>& out) const = 0;
    virtual FsError freeSpace(const std::string& path, uint64_t& outBytes) const = 0;
};

class PosixReadHandle final : public ReadHandle {
public:
    explicit PosixReadHandle(FILE* f) : file_(f) {}
    ~PosixReadHandle() override {
        if (file_) std::fclose(file_);
    }
    FsError read(uint8_t* dst, size_t maxBytes, size_t& outRead) override {
        outRead = 0;
        if (!file_) return FsError::IoError;
        size_t n = std::fread(dst, 1, maxBytes, file_);
        if (n < maxBytes && std::ferror(file_)) return FsError::IoError;
        outRead = n;
        return FsError::Ok;
    }
    FsError seek(uint64_t offset) override {
        if (!file_) return FsError::IoError;
        static_assert(sizeof(long) >= 8, "64-bit long required for fseek");
        if (std::fseek(file_, static_cast<long>(offset), SEEK_SET) != 0) return FsError::IoError;
        return FsError::Ok;
    }

private:
    FILE* file_ = nullptr;
};

class PosixReadOnlyFs final : public ReadOnlyFs {
public:
    static FsError mapErrno(int err) {
        if (err == ENOENT) return FsError::NotFound;
        if (err == EACCES || err == EPERM) return FsError::PermissionDenied;
        if (err == ENOTDIR) return FsError::NotDir;
        if (err == EISDIR) return FsError::NotFile;
        return FsError::IoError;
    }

    StatInfo stat(const std::string& path) const override {
        StatInfo info;
        struct stat st{};
#ifdef __SWITCH__
        if (::stat(path.c_str(), &st) != 0) {
            info.error = mapErrno(errno);
            return info;
        }
#else
        if (::lstat(path.c_str(), &st) != 0) {
            info.error = mapErrno(errno);
            return info;
        }
        if (S_ISLNK(st.st_mode)) {
            info.isSymlink = true;
            info.error = FsError::SymlinkRejected;
            return info;
        }
#endif
        info.isFile = S_ISREG(st.st_mode);
        info.isDir = S_ISDIR(st.st_mode);
        info.size = st.st_size > 0 ? static_cast<uint64_t>(st.st_size) : 0u;
        return info;
    }

    FsError listDir(const std::string& path,
                    std::vector<DirEntry>& out,
                    size_t maxEntries) const override {
        out.clear();
        auto st = stat(path);
        if (st.error != FsError::Ok) return st.error;
        if (!st.isDir) return FsError::NotDir;
        DIR* dir = opendir(path.c_str());
        if (!dir) return mapErrno(errno);
        FsError err = FsError::Ok;
        for (;;) {
            errno = 0;
            struct dirent* ent = readdir(dir);
            if (!ent) {
                if (errno != 0) err = mapErrno(errno);
                break;
            }
            if (std::strcmp(ent->d_name, ".") == 0 || std::strcmp(ent->d_name, "..") == 0) {
                continue;
            }
            if (out.size() >= maxEntries) break;
            std::string child = path;
            if (!child.empty() && child.back() != '/') child.push_back('/');
            child += ent->d_name;
            auto cst = stat(child);
            DirEntry de;
            de.name = ent->d_name;
            de.isDir = cst.error == FsError::Ok && cst.isDir;
            de.isFile = cst.error == FsError::Ok && cst.isFile;
            de.isSymlink = cst.isSymlink;
            out.push_back(std::move(de));
        }
        closedir(dir);
        return err;
    }

    FsError openRead(const std::string& path, std::unique_ptr<ReadHandle>& out) const override {
        out.reset();
        auto st = stat(path);
        if (st.error != FsError::Ok) return st.error;
        if (!st.isFile) return FsError::NotFile;
        FILE* f = std::fopen(path.c_str(), "rb");
        if (!f) return mapErrno(errno);
        out = std::make_unique<PosixReadHandle>(f);
        return FsError::Ok;
    }

    FsError freeSpace(const std::string& path, uint64_t& outBytes) const override {
        outBytes = 0;
#ifdef __SWITCH__
        if (path.compare(0, 5, "sdmc:") == 0) {
            if (FsFileSystem* sdmc = fsdevGetDeviceFileSystem("sdmc")) {
                s64 bytes = 0;
                if (R_SUCCEEDED(fsFsGetFreeSpace(sdmc, "/", &bytes)) && bytes >= 0) {
                    outBytes = static_cast<uint64_t>(bytes);
                    return FsError::Ok;
                }
            }
        }
#endif
        struct statvfs sv{};
        std::string target = path;
        if (target.compare(0, 5, "sdmc:") == 0) target = "sdmc:/";
        if (::statvfs(target.c_str(), &sv) != 0) return mapErrno(errno);
        uint64_t frsize = sv.f_frsize ? static_cast<uint64_t>(sv.f_frsize)
                                      : static_cast<uint64_t>(sv.f_bsize);
        outBytes = static_cast<uint64_t>(sv.f_bavail) * frsize;
        return FsError::Ok;
    }
};

} // namespace install
