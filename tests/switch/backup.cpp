#define _POSIX_C_SOURCE 200809L
// Private nxlink harness. Run twice on a fresh isolated fixture.
#include "backup/manager.hpp"
#include "settings/storage.hpp"
#include <cstdio>
#include <string>
#include <switch.h>
using namespace backup;
namespace {
const std::string root = "sdmc:/switch/p8-fault";
const std::string save = root + "/gh3/1234567890ABCDEF/415607F7/00000001/Progreso/s001.d";
const std::string cfg = root + "/gh3.toml";
const std::string excluded = root + "/gh3/achievements/names.toml";
settings::PosixSettingsFs disk;
std::string failure, token;
bool inject(const char *p) {
    return failure == p || (failure == "interrupt" && !strcmp(p, "replace"));
}
bool put(const std::string &name, const std::string &data) {
    return disk.ensureDirs(name.substr(0, name.rfind('/'))) == install::FsError::Ok &&
           disk.writeAllAndSync(name, data) == install::FsError::Ok;
}
bool equal(const std::string &name, const std::string &want) {
    std::string got;
    return disk.readAll(name, got) == install::FsError::Ok && got == want;
}
void configure(Job &j) {
    j.root = root;
    j.store = "sdmc:/switch/p8-fault-store";
    j.fault = inject;
}
bool run(FILE *log) {
    Job setup;
    configure(setup);
    auto perform = [&](Action action, Status expected, const char *point = "") {
        Job j;
        configure(j);
        j.action = action;
        j.expected = token;
        failure = point;
        j.cancel = failure == "cancel";
        auto r = j.run();
        fprintf(log,
                "action=%d fault=%s status=%d expected=%d scan_us=%llu verify_us=%llu "
                "total_us=%llu bytes=%llu\n",
                int(action), point, int(r.status), int(expected), (unsigned long long)r.scanUs,
                (unsigned long long)r.verifyUs, (unsigned long long)r.totalUs,
                (unsigned long long)r.bytes);
        if (!r.token.empty()) token = r.token;
        return r.status == expected;
    };
    std::string original(262144, 'a'), later(262144, 'b');
    auto intact = [&] {
        return equal(cfg, "later") && equal(save, later) && equal(excluded, "excluded");
    };
    if (setup.pending()) {
        if (!perform(Action::Inspect, Status::Recovered) || !intact() || setup.pending())
            return false;
        fprintf(log, "restart recovery and exclusions OK\n");
        if (!perform(Action::Restore, Status::Restored) || !equal(cfg, "first") ||
            !equal(save, original) || !equal(excluded, "excluded"))
            return false;
        if (!perform(Action::Create, Status::Created)) return false;
        auto payload = setup.directory() + "/b/0.bin";
        if (!put(payload, "wrong") || !perform(Action::Restore, Status::Invalid) ||
            !equal(cfg, "first") || !equal(save, original))
            return false;
        fprintf(log, "restore, replacement, corrupt rejection OK\n");
        return true;
    }
    if (disk.exists(root) || disk.exists(setup.store)) return false;
    if (!put(cfg, "first") || !put(save, original) || !put(excluded, "excluded") ||
        !perform(Action::Inspect, Status::Ready) || !perform(Action::Create, Status::Created) ||
        !put(cfg, "later") || !put(save, later) || !perform(Action::Inspect, Status::Ready))
        return false;
    auto old = token;
    if (!perform(Action::Create, Status::Error, "stage") ||
        !perform(Action::Inspect, Status::Ready) || old != token ||
        !perform(Action::Restore, Status::Cancelled, "cancel") || !intact() ||
        !perform(Action::Restore, Status::Recovered, "replace") || !intact())
        return false;
    fprintf(log, "failed creation preserved backup, cancel and rollback OK\n");
    return perform(Action::Restore, Status::Blocked, "interrupt") && setup.pending() &&
           equal(cfg, "first") && equal(save, later);
}
} // namespace
int main() {
    if (R_FAILED(socketInitializeDefault())) return 1;
    int fd = nxlinkConnectToHost(false, false);
    if (fd < 0) {
        socketExit();
        return 1;
    }
    FILE *log = fdopen(fd, "w");
    if (!log) {
        close(fd);
        socketExit();
        return 1;
    }
    setvbuf(log, nullptr, _IOLBF, 0);
    bool ok = run(log);
    fprintf(log, "%s\n", ok ? "COMPLETE" : "FAILED");
    fflush(log);
    svcSleepThread(1000000000LL);
    fclose(log);
    socketExit();
    return ok ? 0 : 1;
}
