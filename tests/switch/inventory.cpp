#define _POSIX_C_SOURCE 200809L
// Standalone nxlink test utility. Only paths, lengths and digests leave the SD.
#include <initializer_list>
#include <switch.h>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>

static FILE* output;
static unsigned char buffer[128 * 1024];
static bool walk(const char* path, int depth, bool optional = false) {
    struct stat st{};
    if (stat(path, &st)) {
        if (!optional || errno != ENOENT) return false;
        fprintf(output, "ABSENT %s\n", path);
        return true;
    }
    if (S_ISREG(st.st_mode)) {
        FILE* file = fopen(path, "rb");
        if (!file) return false;
        Sha256Context ctx;
        sha256ContextCreate(&ctx);
        long long total = 0;
        while (auto n = fread(buffer, 1, sizeof buffer, file)) {
            sha256ContextUpdate(&ctx, buffer, n);
            total += n;
        }
        bool valid = !ferror(file) && total == st.st_size;
        fclose(file);
        if (!valid) return false;
        unsigned char digest[32];
        sha256ContextGetHash(&ctx, digest);
        fprintf(output, "FILE ");
        for (auto b : digest) fprintf(output, "%02x", b);
        fprintf(output, " %lld %s\n", total, path);
        return true;
    }
    if (!depth || !S_ISDIR(st.st_mode)) return false;
    DIR* dir = opendir(path);
    if (!dir) return false;
    bool ok = true;
    for (;;) {
        errno = 0;
        auto* entry = readdir(dir);
        if (!entry) { ok = errno == 0; break; }
        const char* name = entry->d_name;
        if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
        char child[1024];
        int n = snprintf(child, sizeof child, "%s/%s", path, name);
        if (n < 0 || n >= int(sizeof child) || strpbrk(name, "\r\n") ||
            !walk(child, depth - 1)) { ok = false; break; }
    }
    closedir(dir);
    return ok;
}

int main() {
    if (R_FAILED(socketInitializeDefault())) return 1;
    int fd = nxlinkConnectToHost(false, false);
    output = fd < 0 ? nullptr : fdopen(fd, "w");
    bool ok = output != nullptr;
    if (ok) {
        setvbuf(output, nullptr, _IOLBF, 0);
        fprintf(output, "BEGIN\n");
        for (auto path : {"sdmc:/switch/gh3-nx/gh3-nx.nro", "sdmc:/switch/gh3-nx/gh3.toml",
                          "sdmc:/switch/gh3-nx/game/default.xex",
                          "sdmc:/switch/gh3-nx/gh3/B13EBABEBABEBABE/415607F7/00000001",
                          "sdmc:/switch/gh3-nx/gh3/0000000000000000/415607F7/00000002",
                          "sdmc:/switch/gh3-nx/gh3/achievements", "sdmc:/config/sys-clk/config.ini"}) {
            if (!walk(path, 10, true)) { fprintf(output, "ERROR %s\n", path); ok = false; }
        }
        fprintf(output, "%s\n", ok ? "COMPLETE" : "INCOMPLETE");
        fflush(output);
        svcSleepThread(2000000000LL);
        fclose(output);
    } else if (fd >= 0) {
        close(fd);
    }
    socketExit();
    return ok ? 0 : 1;
}
