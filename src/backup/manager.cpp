#include "backup/manager.hpp"
#include "install/manager.hpp"
#include "install/paths.hpp"
#include "install/sha256.hpp"
#include "settings/storage.hpp"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
namespace backup {
namespace {
using namespace std;
using install::Sha256;
using E = install::FsError;
const install::PosixReadOnlyFs fs;
const settings::PosixSettingsFs disk;
constexpr auto config = "gh3.toml";
constexpr auto awards = "gh3/achievements/415607F7.toml";
constexpr auto profileRoot = "gh3/415607F7/profile/";
constexpr auto headers = "/415607F7/Headers/00000001/";
constexpr auto saves = "/415607F7/00000001/";
constexpr unsigned limit = 1024;
using Files = map<string, pair<uint64_t, string>>;
uint64_t micros() {
    return chrono::duration_cast<chrono::microseconds>(
               chrono::steady_clock::now().time_since_epoch())
        .count();
}
string digest(const string &s) {
    Sha256 h;
    h.update(reinterpret_cast<const uint8_t *>(s.data()), s.size());
    return Sha256::toHex(h.finish());
}
bool hex(const string &s, size_t n) {
    return s.size() == n && s.find_first_not_of("0123456789abcdefABCDEF") == string::npos;
}
bool containerName(const string &n) {
    return n == "Progress" || n == "Progreso" || n == "Fortschritt" || n == "Progression" ||
           n == "Progresso";
}
string folded(string s) {
    for (auto &ch : s)
        if (ch >= 'a' && ch <= 'z') ch -= 32;
    return s;
}
bool saveName(const string &n) {
    return n == "toc.dat" || n == "__thumbnail.png" ||
           (n.size() == 6 && n[0] == 's' && n.substr(4) == ".d" &&
            n.find_first_not_of("0123456789", 1) == 4);
}
bool profileName(const string &n) {
    return install::isValidSegment(n) && n.back() != '.' &&
           n.find_first_of("*?<>|\"") == string::npos && n.size() <= 64;
}
// XAM UserProfile::Setting::is_title_specific and SaveSetting's %08X filename.
bool profileSetting(const string &n) {
    return hex(n, 8) && (strtoul(n.c_str(), nullptr, 16) & 0x3f00) == 0x3f00;
}
bool headerName(const string &n) {
    return n.size() > 7 && n.substr(n.size() - 7) == ".header" &&
           containerName(n.substr(0, n.size() - 7));
}
unsigned category(const string &p) {
    if (p == config) return 4;
    if (p == awards) return 2;
    if (p.compare(0, strlen(profileRoot), profileRoot) == 0) {
        auto start = strlen(profileRoot), end = p.find('/', start);
        return end != string::npos && profileName(p.substr(start, end - start)) &&
                       profileSetting(p.substr(end + 1))
                   ? 1
                   : 0;
    }
    if (p.compare(0, 4, "gh3/") || !hex(p.substr(4, 16), 16)) return 0;
    if (p.compare(20, strlen(headers), headers) == 0)
        return headerName(p.substr(20 + strlen(headers))) ? 1 : 0;
    if (p.compare(20, strlen(saves), saves)) return 0;
    auto start = 20 + strlen(saves), end = p.find('/', start);
    return end != string::npos && containerName(p.substr(start, end - start)) &&
                   saveName(p.substr(end + 1))
               ? 1
               : 0;
}
unsigned mask(const Files &files) {
    unsigned result = 0;
    for (auto &f : files)
        result |= category(f.first);
    return result;
}
// Check all existing ancestors before using any POSIX operation.
bool safe(const string &path, bool dir = false) {
    if (!install::isValidRootPath(path)) return false;
    size_t i = path.front() == '/' ? 1 : 6;
    do {
        i = path.find('/', i);
        auto name = path.substr(0, i);
        auto st = fs.stat(name);
        if (st.error == E::NotFound) return true;
        if (st.error != E::Ok) return false;
        if (i == string::npos) {
#ifndef __SWITCH__
            struct stat raw{};
            if (!dir && (::lstat(path.c_str(), &raw) != 0 || raw.st_nlink != 1)) return false;
#endif
            return dir ? st.isDir : st.isFile;
        }
        if (!st.isDir) return false;
        ++i;
    } while (i < path.size());
    return false;
}
bool absent(const string &path) {
    return safe(path) && fs.stat(path).error == E::NotFound;
}
bool erase(const string &path) {
    return absent(path) || (safe(path) && disk.removeFile(path) == E::Ok);
}
bool writeSync(const string &p, const string &s) {
    string check;
    return safe(p) && disk.ensureDirs(p.substr(0, p.rfind('/'))) == E::Ok &&
           disk.writeAllAndSync(p, s) == E::Ok && disk.readAll(p, check) == E::Ok && check == s;
}
bool list(const string &dir, vector<install::DirEntry> &entries) {
    entries.clear();
    if (!safe(dir, true)) return false;
    if (fs.stat(dir).error == E::NotFound) return true;
    return fs.listDir(dir, entries, 4097) == E::Ok && entries.size() <= 4096;
}
bool scan(const string &root, Files &out) {
    out.clear();
    if (!safe(root, true) || !fs.stat(root).isDir) return false;
    set<string> seen;
    auto add = [&](const string &rel) {
        string p = root + "/" + rel;
        if (!category(rel) || !safe(p)) return false;
        auto st = fs.stat(p);
        if (st.error == E::NotFound) return true;
        if (!st.isFile || st.size > 0xffffffffULL || out.size() >= limit ||
            !seen.insert(folded(rel)).second)
            return false;
        out[rel] = {st.size, ""};
        return true;
    };
    if (!add(config) || !add(awards)) return false;
    vector<install::DirEntry> profiles, dirs, entries;
    if (!list(root + "/gh3/415607F7/profile", profiles)) return false;
    for (auto &profile : profiles) {
        if (profile.isFile) continue;
        string dir = string(profileRoot) + profile.name;
        if (!profile.isDir || !profileName(profile.name) || !list(root + "/" + dir, entries))
            return false;
        for (auto &e : entries)
            if (profileSetting(e.name) && (!e.isFile || !add(dir + "/" + e.name))) return false;
    }
    if (!list(root + "/gh3", profiles)) return false;
    for (auto &profile : profiles) {
        if (!hex(profile.name, 16)) continue;
        string headerDir = "gh3/" + profile.name + headers;
        if (!list(root + "/" + headerDir.substr(0, headerDir.size() - 1), entries)) return false;
        for (auto &e : entries)
            if (headerName(e.name) && (!e.isFile || !add(headerDir + e.name))) return false;
        string base = "gh3/" + profile.name + saves;
        if (!profile.isDir || !list(root + "/" + base.substr(0, base.size() - 1), dirs))
            return false;
        for (auto &dir : dirs) {
            if (!containerName(dir.name)) {
                for (auto name :
                     {"Progress", "Progreso", "Fortschritt", "Progression", "Progresso"})
                    if (folded(name) == folded(dir.name)) return false;
                continue;
            }
            auto rel = base + dir.name;
            if (!dir.isDir || !list(root + "/" + rel, entries)) return false;
            for (auto &e : entries) {
                if (saveName(e.name)) {
                    if (!e.isFile || !add(rel + "/" + e.name)) return false;
                } else {
                    auto lower = e.name;
                    for (auto &ch : lower)
                        if (ch >= 'A' && ch <= 'Z') ch += 32;
                    if (saveName(lower)) return false;
                }
            }
        }
    }
    return true;
}
bool transfer(Job &job, const string &src, const string &dst, pair<uint64_t, string> &info) {
    if (!safe(src) || job.fail("read")) return false;
    unique_ptr<install::ReadHandle> file;
    if (fs.openRead(src, file) != E::Ok) return false;
    int fd = -1;
    if (!dst.empty()) {
        if (!safe(dst) || disk.ensureDirs(dst.substr(0, dst.rfind('/'))) != E::Ok ||
            job.fail("write"))
            return false;
        fd = ::open(dst.c_str(), O_WRONLY | O_TRUNC | O_CREAT, 0644);
        if (fd < 0) return false;
    }
    Sha256 h;
    vector<uint8_t> buf(32768);
    uint64_t total = 0;
    bool ok = true;
    while (ok) {
        size_t got = 0;
        if ((!job.committing && job.cancel) || file->read(buf.data(), buf.size(), got) != E::Ok) {
            ok = false;
            break;
        }
        if (!got) break;
        total += got;
        job.processed.fetch_add(got, std::memory_order_relaxed);
        if (total > info.first) {
            ok = false;
            break;
        }
        h.update(buf.data(), got);
        if (fd >= 0 && ::write(fd, buf.data(), got) != ssize_t(got)) ok = false;
    }
    if (fd >= 0) {
        if (::fsync(fd) != 0) ok = false;
        if (::close(fd) != 0) ok = false;
    }
    if (!ok || total != info.first) return false;
    auto hash = Sha256::toHex(h.finish());
    if (info.second.empty()) info.second = hash;
    return hash == info.second;
}
string blob(const string &dir, unsigned i) {
    return dir + "/" + to_string(i) + ".bin";
}
bool verify(Job &j, const string &dir, Files &data, bool live) {
    unsigned i = 0;
    if (live) {
        Files actual;
        if (!scan(dir, actual) || actual.size() != data.size()) return false;
        for (auto &f : data)
            if (!actual.count(f.first)) return false;
    }
    for (auto &f : data)
        if (!transfer(j, live ? dir + "/" + f.first : blob(dir, i++), "", f.second)) return false;
    return true;
}
bool validDate(const string &date) {
    if (date.size() != 19) return false;
    tm parsed{};
    istringstream in(date);
    in >> get_time(&parsed, "%Y-%m-%d %H:%M:%S");
    char stamp[32];
    return !in.fail() && strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", &parsed) &&
           date == stamp;
}
struct Snapshot {
    Files files;
    string date, version, dir, seal;
    uint64_t generation = 0;
    string manifest(const Job &j) const {
        string text = "GH3-NS 1\n" + j.root + "\n" + version + "\n" + date + "\n" +
                      to_string(generation) + "\n" + to_string(mask(files)) + "\n";
        for (auto &f : files)
            text += to_string(f.second.first) + " " + f.second.second + " " + f.first + "\n";
        return text;
    }
    bool read(Job &j) {
        set<string> seen;
        string text, header, root, line;
        if (!safe(dir + "/manifest") || disk.readAll(dir + "/manifest", text) != E::Ok ||
            digest(text) != seal)
            return false;
        istringstream in(text);
        if (!getline(in, header) || header != "GH3-NS 1" || !getline(in, root) || root != j.root ||
            !getline(in, version) || version.empty() || install::hasUnsafeChars(version) ||
            !getline(in, date) || !validDate(date) || !(in >> generation) || !generation ||
            generation >= UINT64_MAX - 1)
            return false;
        unsigned flags;
        if (!(in >> flags)) return false;
        getline(in, line);
        while (getline(in, line)) {
            istringstream row(line);
            uint64_t size;
            string hash, path;
            if (!(row >> size >> hash) || row.get() != ' ' || !getline(row, path) ||
                size > 0xffffffffULL || !hex(hash, 64) || !category(path) ||
                !seen.insert(folded(path)).second || files.size() >= limit)
                return false;
            files[path] = {size, hash};
        }
        return text == manifest(j) && verify(j, dir, files, false);
    }
    bool stage(Job &j) {
        time_t t = time(nullptr);
        tm utc{};
        char stamp[32];
        if (!gmtime_r(&t, &utc) || !strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", &utc))
            return false;
        date = stamp;
        version = j.version.empty() ? "unknown" : j.version;
        if (install::hasUnsafeChars(version)) return false;
        unsigned i = 0;
        for (auto &f : files)
            if (!transfer(j, j.root + "/" + f.first, blob(dir, i++), f.second)) return false;
        auto text = manifest(j);
        seal = digest(text);
        if (j.fail("beforeRecheck")) return false;
        return verify(j, dir, files, false) && writeSync(dir + "/manifest", text) &&
               verify(j, j.root, files, true);
    }
};
bool clearSlot(const string &dir) {
    vector<install::DirEntry> entries;
    if (!list(dir, entries) || !erase(dir + "/seal")) return false;
    for (auto &e : entries) {
        auto n = e.name;
        if (n == "seal") continue;
        if (n != "manifest" && n != "plan" && n != "journal" &&
            !(n.size() > 4 && n.size() <= 8 && n.substr(n.size() - 4) == ".bin" &&
              n.find_first_not_of("0123456789") == n.size() - 4))
            return false;
        if (!erase(dir + "/" + n)) return false;
    }
    return true;
}
bool apply(Job &j, Snapshot &target, const Files &previous, bool rollback) {
    unsigned i = 0;
    for (auto &f : target.files) {
        if (!transfer(j, blob(target.dir, i++), j.root + "/" + f.first, f.second)) return false;
        if (!rollback && j.fail("replace")) return false;
    }
    for (auto &f : previous)
        if (!target.files.count(f.first)) {
            if (!erase(j.root + "/" + f.first) || (!rollback && j.fail("delete"))) return false;
        }
    return verify(j, j.root, target.files, true);
}
bool recover(Job &j, const string &base) {
    j.committing = true;
    Snapshot undo;
    undo.dir = base + "/undo";
    Files current;
    string journal, plan;
    if (!safe(base + "/pending") || !safe(undo.dir + "/journal") ||
        disk.readAll(undo.dir + "/journal", journal) != E::Ok || !safe(undo.dir + "/plan") ||
        disk.readAll(undo.dir + "/plan", plan) != E::Ok || journal.size() != 128 ||
        journal.substr(64) != digest(plan))
        return false;
    undo.seal = journal.substr(0, 64);
    if (!undo.read(j) || !scan(j.root, current)) return false;
    // Never delete files introduced by another writer after an interruption.
    istringstream paths(plan);
    set<string> allowed;
    string path;
    while (getline(paths, path))
        if (!category(path) || !allowed.insert(path).second) return false;
    for (auto &f : current)
        if (!undo.files.count(f.first) && !allowed.count(f.first)) return false;
    if (!apply(j, undo, current, true) || !erase(base + "/pending")) return false;
    clearSlot(undo.dir);
    return true;
}
void describe(const Job &j, Report &r, const Snapshot &active, const Files &current) {
    r.categories = mask(current);
    r.available = !active.dir.empty();
    r.date = active.date;
    r.count = active.files.size();
    r.bytes = 0;
    r.removed = 0;
    for (auto &f : active.files)
        r.bytes += f.second.first;
    for (auto &f : current)
        if (!active.files.count(f.first)) ++r.removed;
    // Bind consent to both the verified backup and current inventory.
    string inventory;
    for (auto &f : current)
        inventory += f.first + " " + to_string(f.second.first) + " " + f.second.second + "\n";
    r.token = digest(j.root + "\n" + active.seal + inventory);
}
Status execute(Job &j, Report &r) {
    auto base = j.directory();
    r.root = j.root;
    if (!install::isValidRootPath(j.root) || j.root.empty() || j.root.back() == '/' ||
        !install::isValidRootPath(j.store) || install::isContainedInRoot(j.root, j.store) ||
        install::isContainedInRoot(j.store, j.root) || !safe(base, true))
        return Status::Incompatible;
    bool recovered = j.pending();
    if (recovered && !recover(j, base)) return Status::Blocked;
    j.committing = false;
    // Settings retains its journal even after a successful transaction.
    if (!j.settingsJournal.empty() && !absent(j.settingsJournal)) {
        string journal;
        if (!safe(j.settingsJournal) || disk.readAll(j.settingsJournal, journal) != E::Ok)
            return Status::Blocked;
        bool complete = false;
        for (auto state : {"COMMITTED", "ROLLED_BACK", "RECOVERED", "RESTORED"})
            if (journal.find(string("version=1\nstate=") + state + "\n") == 0) complete = true;
        if (!complete) return Status::Blocked;
    }
    if (!j.executable.empty()) {
        install::InstallationReport executable;
        if (!install::isContainedInRoot(j.root, j.executable)) return Status::Incompatible;
        const auto st = fs.stat(j.executable);
        if (!st.isFile || !install::Manager::validateNroHeader(fs, j.executable, st.size, executable) ||
            executable.nroNacpName == "GH3-NS Launcher")
            return Status::Incompatible;
        j.version = executable.nroNacpVersion;
    }
    auto start = micros();
    Files current;
    if (!scan(j.root, current)) return Status::Error;
    r.scanUs = micros() - start;
    r.categories = mask(current);
    start = micros();
    Snapshot active;
    bool incomplete = false;
    string next = base + "/a";
    for (auto suffix : {"/a", "/b"}) {
        Snapshot s;
        s.dir = base + suffix;
        if (absent(s.dir + "/seal")) continue;
        if (!safe(s.dir + "/seal") || disk.readAll(s.dir + "/seal", s.seal) != E::Ok)
            return Status::Invalid;
        // An incomplete seal cannot publish the staged files. A complete but
        // mismatched digest is corruption and must never trigger silent fallback.
        if (s.seal.size() < 64) {
            incomplete = true;
            continue;
        }
        if (!s.read(j)) return Status::Invalid;
        if (s.generation > active.generation) active = std::move(s);
    }
    if (incomplete && active.dir.empty()) return Status::Invalid;
    r.verifyUs = micros() - start;
    for (auto &f : current)
        if (!transfer(j, j.root + "/" + f.first, "", f.second)) return Status::Error;
    if (active.dir == next) next = base + "/b";
    describe(j, r, active, current);
    if (recovered) return Status::Recovered;
    if (j.action == Action::Inspect) return Status::Ready;
    if (j.expected != r.token) return Status::Changed;
    bool restore = j.action == Action::Restore;
    if (restore && !r.available) return Status::Invalid;
    if (restore) {
        set<string> live;
        for (auto &f : current)
            live.insert(folded(f.first));
        for (auto &f : active.files) {
            if (!safe(j.root + "/" + f.first) ||
                (live.count(folded(f.first)) && !current.count(f.first)))
                return Status::Invalid;
        }
    }
    uint64_t need = 1048576, freeBytes = 0;
    for (auto &f : current)
        need += f.second.first + 131072;
    if (restore)
        for (auto &f : active.files)
            need += f.second.first + 131072;
    if (j.fail("space") || disk.freeSpace(j.root, freeBytes) != E::Ok || freeBytes < need)
        return Status::Space;
    Snapshot stage;
    stage.files = current;
    stage.dir = restore ? base + "/undo" : next;
    stage.generation = active.generation + 1;
    if (!clearSlot(stage.dir)) return Status::Error;
    if (!stage.stage(j) || j.fail("stage")) {
        clearSlot(stage.dir);
        return Status::Error;
    }
    j.committing = true;
    if (j.cancel) {
        clearSlot(stage.dir);
        return Status::Cancelled;
    }
    if (!restore) {
        if (!writeSync(next + "/seal", stage.seal)) {
            clearSlot(next);
            return Status::Error;
        }
        // Publication is complete. A failed cleanup must never invalidate the new snapshot.
        if (r.available) clearSlot(active.dir);
        describe(j, r, stage, current);
        return Status::Created;
    }
    // The verified manual snapshot stays immutable until the journal is retired.
    string plan;
    for (auto &f : active.files)
        plan += f.first + "\n";
    if (!writeSync(stage.dir + "/plan", plan) ||
        !writeSync(stage.dir + "/journal", stage.seal + digest(plan))) {
        clearSlot(stage.dir);
        return Status::Error;
    }
    // The empty marker needs no payload. All rollback data is already durable.
    if (!writeSync(base + "/pending", "")) {
        if (!erase(base + "/pending")) return Status::Blocked;
        clearSlot(stage.dir);
        return Status::Error;
    }
    bool ok = apply(j, active, current, false);
    if (j.fail("interrupt")) return Status::Blocked;
    if (!ok) return recover(j, base) ? Status::Recovered : Status::Blocked;
    if (!erase(base + "/pending")) return Status::Blocked;
    clearSlot(stage.dir);
    describe(j, r, active, active.files);
    return Status::Restored;
}
} // namespace
string Job::directory() const {
#ifdef __SWITCH__
    // The SD filesystem is case insensitive. Aliases must share a recovery gate.
    string id = root;
    for (auto &c : id)
        if (c >= 'A' && c <= 'Z') c += 32;
    return store + "/" + digest(id);
#else
    return store + "/" + digest(root);
#endif
}
bool Job::pending() const {
    return !absent(directory() + "/pending");
}
Report Job::run() {
    auto start = micros();
    Report r;
    r.status = execute(*this, r);
    if (cancel && !committing) r.status = Status::Cancelled;
    r.totalUs = micros() - start;
    return r;
}
} // namespace backup
