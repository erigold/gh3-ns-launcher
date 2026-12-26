#pragma once
#include "install/filesystem.hpp"
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <vector>

#ifdef __SWITCH__
#include <switch.h>
#endif

namespace settings {

// Transactional filesystem boundary confined exclusively to Settings Manager
// (gh3.toml target + launcher-owned backup directory).
struct SettingsFs {
    virtual ~SettingsFs() = default;
    virtual install::FsError readAll(const std::string& path, std::string& out) const = 0;
    virtual install::FsError writeAllAndSync(const std::string& path,
                                             const std::string& data) const = 0;
    virtual install::FsError renameFile(const std::string& from, const std::string& to) const = 0;
    virtual install::FsError removeFile(const std::string& path) const = 0;
    virtual install::FsError ensureDirs(const std::string& dirPath) const = 0;
    virtual bool exists(const std::string& path) const = 0;
    virtual install::FsError freeSpace(const std::string& path, uint64_t& outBytes) const = 0;
};

class PosixSettingsFs final : public SettingsFs {
public:
    static install::FsError mapErrno(int err) {
        return install::PosixReadOnlyFs::mapErrno(err);
    }

    install::FsError readAll(const std::string& path, std::string& out) const override {
        out.clear();
        struct stat st{};
#ifdef __SWITCH__
        if (::stat(path.c_str(), &st) != 0) return mapErrno(errno);
#else
        if (::lstat(path.c_str(), &st) != 0) return mapErrno(errno);
        if (S_ISLNK(st.st_mode)) return install::FsError::SymlinkRejected;
#endif
        if (!S_ISREG(st.st_mode)) return install::FsError::NotFile;
        if (st.st_size < 0 || st.st_size > 262144) return install::FsError::IoError;
        FILE* f = std::fopen(path.c_str(), "rb");
        if (!f) return mapErrno(errno);
        out.resize(static_cast<size_t>(st.st_size));
        size_t got = out.empty() ? 0u : std::fread(out.data(), 1, out.size(), f);
        bool err = std::ferror(f) != 0;
        std::fclose(f);
        if (err || got != out.size()) {
            out.clear();
            return install::FsError::IoError;
        }
        return install::FsError::Ok;
    }

    install::FsError writeAllAndSync(const std::string& path,
                                     const std::string& data) const override {
        int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0) return mapErrno(errno);
        size_t offset = 0;
        bool ok = true;
        while (offset < data.size()) {
            ssize_t n = ::write(fd, data.data() + offset, data.size() - offset);
            if (n < 0) {
                if (errno == EINTR) continue;
                ok = false;
                break;
            }
            if (n == 0) {
                ok = false;
                break;
            }
            offset += static_cast<size_t>(n);
        }
        // On Switch libnx fs_dev, fsync(fd) invokes fsFileFlush() through fsp-srv.
        if (ok && ::fsync(fd) != 0) ok = false;
        if (::close(fd) != 0) ok = false;
        return ok ? install::FsError::Ok : install::FsError::IoError;
    }

    install::FsError renameFile(const std::string& from, const std::string& to) const override {
        if (::rename(from.c_str(), to.c_str()) != 0) {
            return mapErrno(errno);
        }
        return install::FsError::Ok;
    }

    install::FsError removeFile(const std::string& path) const override {
        if (::unlink(path.c_str()) != 0) {
            if (errno == ENOENT) return install::FsError::NotFound;
            return mapErrno(errno);
        }
        return install::FsError::Ok;
    }

    install::FsError ensureDirs(const std::string& dirPath) const override {
        if (dirPath.empty()) return install::FsError::InvalidPath;
        std::string cur;
        size_t start = 0;
        if (dirPath.compare(0, 6, "sdmc:/") == 0) {
            cur = "sdmc:/";
            start = 6;
        } else if (dirPath.front() == '/') {
            cur = "/";
            start = 1;
        } else {
            return install::FsError::InvalidPath;
        }
        while (start < dirPath.size()) {
            size_t slash = dirPath.find('/', start);
            std::string seg = (slash == std::string::npos) ? dirPath.substr(start)
                                                           : dirPath.substr(start, slash - start);
            if (!seg.empty()) {
                if (!cur.empty() && cur.back() != '/') cur.push_back('/');
                cur += seg;
                struct stat st{};
                if (::stat(cur.c_str(), &st) != 0) {
                    if (::mkdir(cur.c_str(), 0755) != 0 && errno != EEXIST) {
                        return mapErrno(errno);
                    }
                } else if (!S_ISDIR(st.st_mode)) {
                    return install::FsError::NotDir;
                }
            }
            if (slash == std::string::npos) break;
            start = slash + 1;
        }
        return install::FsError::Ok;
    }

    bool exists(const std::string& path) const override {
        struct stat st{};
        return ::stat(path.c_str(), &st) == 0;
    }

    install::FsError freeSpace(const std::string& path, uint64_t& outBytes) const override {
        install::PosixReadOnlyFs ro;
        return ro.freeSpace(path, outBytes);
    }
};

} // namespace settings
