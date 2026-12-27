#ifdef NDEBUG
#undef NDEBUG
#endif
#include "backup/manager.hpp"
#include "install/sha256.hpp"
#include "ui/navigation.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <unistd.h>
#include <vector>
using namespace backup;
using namespace std;
namespace fs = std::filesystem;
static string failure, mutate;
static void put(const string &, const string &);
static bool fault(const char *point) {
    if (failure == "mutate" && string(point) == "beforeRecheck") put(mutate, "external");
    return failure == point || (failure == "interrupt" && string(point) == "replace");
}
static void put(const string &p, const string &v) {
    fs::create_directories(fs::path(p).parent_path());
    ofstream out(p, ios::binary);
    out << v;
    assert(out);
}
static string get(const string &p) {
    ifstream in(p, ios::binary);
    assert(in);
    return {istreambuf_iterator<char>(in), {}};
}
static string sha(const string &v) {
    install::Sha256 h;
    h.update(reinterpret_cast<const uint8_t *>(v.data()), v.size());
    return install::Sha256::toHex(h.finish());
}
int main() {
    char temp[] = "/private/tmp/backup-XXXXXX";
#ifndef __APPLE__
    string tmp = "/tmp/backup-XXXXXX";
    strcpy(temp, tmp.c_str());
#endif
    assert(mkdtemp(temp));
    string base = temp, root = base + "/game", store = base + "/store", token;
    fs::create_directories(root);
    auto run = [&](Action a, Status want, string inject = "") {
        Job j;
        j.root = root;
        j.store = store;
        j.settingsJournal = base + "/journal.txt";
        j.expected = token;
        j.action = a;
        j.fault = fault;
        failure = inject;
        j.cancel = inject == "cancel";
        auto r = j.run();
        cout << "job " << int(a) << " status " << int(r.status) << " fault " << inject
             << " scan_us " << r.scanUs << " verify_us " << r.verifyUs << " total_us " << r.totalUs
             << " bytes " << r.bytes << endl;
        assert(r.status == want);
        if (!r.token.empty()) token = r.token;
        return r;
    };
    auto inspect = [&] { return run(Action::Inspect, Status::Ready); };
    auto create = [&] {
        inspect();
        return run(Action::Create, Status::Created);
    };
    auto restore = [&] {
        inspect();
        return run(Action::Restore, Status::Restored);
    };
    put(base + "/journal.txt", "version=1\nstate=COMMITTING\n");
    run(Action::Inspect, Status::Blocked);
    put(base + "/journal.txt", "version=1\nstate=COMMITTED\n");
    assert(!create().categories);
    auto cfg = root + "/gh3.toml", ach = root + "/gh3/achievements/415607F7.toml";
    put(cfg, "invalid [");
    put(ach, "new");
    restore();
    assert(!fs::exists(cfg) && !fs::exists(ach));
    string settings("invalid\0toml", 12);
    put(cfg, settings);
    put(ach, "unlocked");
    vector<string> paths;
    for (string profile : {"0000000000000001", "B13EBABEBABEBABE"})
        for (string name : {"Progress", "Progreso", "Fortschritt", "Progression", "Progresso"})
            for (string file : {"s000.d", "s012.d", "toc.dat", "__thumbnail.png"}) {
                auto path = root + "/gh3/" + profile + "/415607F7/00000001/" + name + "/" + file;
                paths.push_back(path);
                put(path, path);
            }
    for (string name : {"User", "Player Two"}) {
        paths.push_back(root + "/gh3/415607F7/profile/" + name + "/63E83FFF");
        put(paths.back(), "binary");
    }
    paths.push_back(root + "/gh3/B13EBABEBABEBABE/415607F7/Headers/00000001/Progress.header");
    for (auto &p : paths)
        put(p, p);
    auto newer = root + "/gh3/1111111111111111/415607F7/00000001/Progress/s001.d";
    vector<string> excluded = {
        root + "/gh3/achievements/names.toml",
        root + "/game/default.xex",
        root + "/gh3/415607F7/profile/User/00000001",
        root + "/gh3/B13EBABEBABEBABE/415607F7/Headers/00000002/Progress.header",
        root + "/gh3.nro",
        root + "/gh3/0000000000000000/415607F7/00000002/a/song",
        newer + ".tmp",
        root + "/cache/x",
        root + "/log"};
    for (auto &p : excluded)
        put(p, "keep");
    auto made = create();
    assert(made.categories == 7 && made.count == 45);
    auto slot = store + "/" + sha(root) + "/b/";
    string manifest = get(slot + "manifest");
    put(cfg, "modified");
    put(ach, "other");
    put(newer, "later");
    fs::remove(paths.front());
    inspect();
    for (auto e : {"space", "write", "read", "stage", "cancel"}) {
        run(Action::Create,
            string(e) == "space"    ? Status::Space
            : string(e) == "read"   ? Status::Invalid
            : string(e) == "cancel" ? Status::Cancelled
                                    : Status::Error,
            e);
        assert(get(slot + "manifest") == manifest && get(cfg) == "modified");
    }
    mutate = cfg;
    run(Action::Create, Status::Error, "mutate");
    assert(get(cfg) == "external" && get(slot + "manifest") == manifest);
    run(Action::Restore, Status::Changed);
    put(cfg, "modified");
    inspect();
    run(Action::Restore, Status::Space, "space");
    run(Action::Restore, Status::Cancelled, "cancel");
    run(Action::Restore, Status::Recovered, "replace");
    assert(get(cfg) == "modified" && get(newer) == "later" && !fs::exists(paths.front()));
    run(Action::Restore, Status::Recovered, "delete");
    assert(get(newer) == "later");
    run(Action::Restore, Status::Blocked, "interrupt");
    assert(fs::exists(store + "/" + sha(root) + "/pending"));
    auto external = paths[1].substr(0, paths[1].rfind('/')) + "/s999.d";
    put(external, "unrelated");
    run(Action::Inspect, Status::Blocked);
    assert(get(external) == "unrelated");
    fs::remove(external);
    run(Action::Inspect, Status::Recovered);
    assert(get(cfg) == "modified" && get(newer) == "later" && !fs::exists(paths.front()));
    restore();
    assert(get(cfg) == settings && get(ach) == "unlocked" && !fs::exists(newer));
    for (auto &p : paths)
        assert(get(p) == p);
    for (auto &p : excluded)
        assert(get(p) == "keep");
    put(cfg, "unchanged");
    inspect();
    auto blob = slot + "0.bin";
    auto bytes = get(blob);
    fs::remove(blob);
    run(Action::Restore, Status::Invalid);
    put(blob, string(bytes.size(), 'x'));
    run(Action::Restore, Status::Invalid);
    fs::remove(blob);
    fs::create_symlink(cfg, blob);
    run(Action::Restore, Status::Invalid);
    fs::remove(blob);
    put(blob, bytes);
    for (string bad : {"../escape", "gh3/../../outside", "/absolute", "gh3/achievements/names.toml",
                       "gh3.toml/../x", "gh3/a"}) {
        string m = manifest;
        m.replace(m.find("gh3.toml"), 8, bad);
        put(slot + "manifest", m);
        put(slot + "seal", sha(m));
        run(Action::Restore, Status::Invalid);
    }
    string wrongRoot = manifest;
    wrongRoot.replace(wrongRoot.find(root), root.size(), base + "/other");
    for (auto &m : vector<string>{"bad", wrongRoot, manifest + manifest, manifest.substr(1)}) {
        put(slot + "manifest", m);
        put(slot + "seal", sha(m));
        run(Action::Restore, Status::Invalid);
    }
    put(slot + "manifest", manifest);
    put(slot + "seal", sha(manifest));
    assert(get(cfg) == "unchanged");
    fs::rename(root + "/gh3", root + "/other");
    fs::create_directory_symlink(root + "/other", root + "/gh3");
    run(Action::Inspect, Status::Error);
    fs::remove(root + "/gh3");
    fs::rename(root + "/other", root + "/gh3");
    root = base + "/alt";
    fs::create_directories(root);
    assert(!inspect().available);
    create();
    assert(get(slot + "manifest") == manifest);
    ui::Navigation nav;
    nav.selected = 6;
    nav.step({}, 1);
    ui::Input a, b;
    a.accept = true;
    b.back = true;
    assert(nav.step(a, 2) == ui::Intent::backupInspect);
    nav.step({}, 3);
    nav.step(a, 4);
    assert(nav.backupConfirm);
    nav.step(b, 5);
    assert(!nav.backupConfirm && nav.detail);
    ui::Input right;
    right.right = true;
    nav.step(right, 6);
    nav.step({}, 7);
    nav.step(a, 8);
    assert(nav.backupConfirm && nav.backupAction == 1);
    nav.step({}, 9);
    assert(nav.step(a, 10) == ui::Intent::backupRestore);
    nav.backupBusy = true;
    assert(nav.step(b, 11) == ui::Intent::backupCancel);
    assert(nav.detail);
    fs::remove_all(base);
}
