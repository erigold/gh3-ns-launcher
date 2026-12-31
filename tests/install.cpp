#include "install/manager.hpp"
#include "install/worker.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>
#include <vector>

using namespace install;
namespace fs = std::filesystem;

static void check(bool ok, const char* msg) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        std::abort();
    }
}

static void putLe32(std::vector<uint8_t>& buf, size_t off, uint32_t v) {
    buf[off + 0] = uint8_t(v & 0xffu);
    buf[off + 1] = uint8_t((v >> 8) & 0xffu);
    buf[off + 2] = uint8_t((v >> 16) & 0xffu);
    buf[off + 3] = uint8_t((v >> 24) & 0xffu);
}

static void putLe64(std::vector<uint8_t>& buf, size_t off, uint64_t v) {
    putLe32(buf, off, uint32_t(v & 0xffffffffu));
    putLe32(buf, off + 4, uint32_t(v >> 32));
}

static void putBe32(std::vector<uint8_t>& buf, size_t off, uint32_t v) {
    buf[off + 0] = uint8_t((v >> 24) & 0xffu);
    buf[off + 1] = uint8_t((v >> 16) & 0xffu);
    buf[off + 2] = uint8_t((v >> 8) & 0xffu);
    buf[off + 3] = uint8_t(v & 0xffu);
}

static std::vector<uint8_t> makeValidNro(const char* nacpVersion, uint8_t salt = 0,
                                         bool modernControls = false,
                                         const char* title = "Guitar Hero III: Legends of Rock") {
    constexpr uint32_t roOffset = 4096;
    const uint32_t roSize = modernControls ? 132u * 1024u : 4096u;
    const uint32_t codeSize = roOffset + roSize + 4096u;
    constexpr uint64_t nacpSize = 16384;
    std::vector<uint8_t> out(codeSize + (nacpVersion ? 56 + nacpSize : 0), 0);
    std::memcpy(out.data() + 16, "NRO0", 4);
    putLe32(out, 20, 0);
    putLe32(out, 24, codeSize);
    putLe32(out, 32, 0);
    putLe32(out, 36, 4096);
    putLe32(out, 40, roOffset);
    putLe32(out, 44, roSize);
    putLe32(out, 48, roOffset + roSize);
    putLe32(out, 52, 4096);
    out[100] = salt; // Synthetic fixture identity.
    size_t cursor = roOffset;
    auto addMarker = [&](const char* marker) {
        const size_t size = std::strlen(marker) + 1;
        std::memcpy(out.data() + cursor, marker, size);
        cursor += size;
    };
    for (auto marker : {"gh3_renderer", "input_guitar_alt", "input_guitar_motion_physical"})
        addMarker(marker);
    if (modernControls) {
        for (auto marker : {"input_control_mode", "guitar_tap", "input_guitar_motion_physical_whammy",
                            "input_guitar_motion_physical_star_power", "input_guitar_motion_star_power_sensitivity"})
            addMarker(marker);
        // The Whammy option crosses a read-chunk boundary.
        cursor = roOffset + 128u * 1024u - 10u;
        addMarker("input_guitar_motion_whammy_sensitivity");
    }
    if (!nacpVersion) return out;

    // ASET header
    std::memcpy(out.data() + codeSize, "ASET", 4);
    putLe32(out, codeSize + 4, 0);
    putLe64(out, codeSize + 8, 0);
    putLe64(out, codeSize + 16, 0);
    putLe64(out, codeSize + 24, 56);
    putLe64(out, codeSize + 32, nacpSize);
    putLe64(out, codeSize + 40, 0);
    putLe64(out, codeSize + 48, 0);
    // NACP name and display version
    std::memcpy(out.data() + codeSize + 56, title, std::strlen(title));
    std::memcpy(out.data() + codeSize + 56 + 0x3060, nacpVersion, std::strlen(nacpVersion));
    return out;
}

static std::vector<uint8_t> makeValidXex(uint32_t titleId,
                                         uint32_t mediaId,
                                         uint32_t entryPoint,
                                         uint8_t salt = 0) {
    std::vector<uint8_t> out(4096, 0);
    std::memcpy(out.data(), "XEX2", 4);
    putBe32(out, 0x14, 2);          // 2 optional headers
    putBe32(out, 0x18, 0x00010100); // entry point
    putBe32(out, 0x1c, entryPoint);
    putBe32(out, 0x20, 0x00040006); // execution info offset
    putBe32(out, 0x24, 0x100);
    putBe32(out, 0x100, mediaId);
    putBe32(out, 0x10c, titleId);
    out[512] = salt;
    return out;
}

static std::string hashBytes(const std::vector<uint8_t>& bytes) {
    Sha256 h;
    h.update(bytes.data(), bytes.size());
    return Sha256::toHex(h.finish());
}

static void writeFile(const fs::path& p, const std::vector<uint8_t>& data) {
    fs::create_directories(p.parent_path());
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    check(bool(f), "write fixture file");
    if (!data.empty()) {
        f.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
    }
    check(bool(f), "flush fixture file");
}

static void writeText(const fs::path& p, const std::string& s) {
    writeFile(p, std::vector<uint8_t>(s.begin(), s.end()));
}

// Fault-injecting wrapper around PosixReadOnlyFs for negative I/O & slow-stream tests.
struct FaultFs final : ReadOnlyFs {
    PosixReadOnlyFs base;
    std::string failStatSubstr;
    std::string failReadSubstr;
    int failReadAfterCalls = -1;

    struct FaultHandle final : ReadHandle {
        std::unique_ptr<ReadHandle> inner;
        int failAfter = -1;
        int calls = 0;
        FsError read(uint8_t* dst, size_t maxBytes, size_t& outRead) override {
            if (failAfter >= 0 && calls >= failAfter) return FsError::IoError;
            ++calls;
            return inner->read(dst, maxBytes, outRead);
        }
        FsError seek(uint64_t offset) override { return inner->seek(offset); }
    };

    StatInfo stat(const std::string& path) const override {
        if (!failStatSubstr.empty() && path.find(failStatSubstr) != std::string::npos) {
            return {FsError::IoError, false, false, false, 0};
        }
        return base.stat(path);
    }
    FsError listDir(const std::string& path,
                    std::vector<DirEntry>& out,
                    size_t maxEntries) const override {
        return base.listDir(path, out, maxEntries);
    }
    FsError openRead(const std::string& path, std::unique_ptr<ReadHandle>& out) const override {
        if (!failReadSubstr.empty() && path.find(failReadSubstr) != std::string::npos &&
            failReadAfterCalls < 0) {
            return FsError::IoError;
        }
        std::unique_ptr<ReadHandle> inner;
        FsError err = base.openRead(path, inner);
        if (err != FsError::Ok) return err;
        if (!failReadSubstr.empty() && path.find(failReadSubstr) != std::string::npos) {
            auto fh = std::make_unique<FaultHandle>();
            fh->inner = std::move(inner);
            fh->failAfter = failReadAfterCalls;
            out = std::move(fh);
            return FsError::Ok;
        }
        out = std::move(inner);
        return FsError::Ok;
    }
    FsError freeSpace(const std::string& path, uint64_t& outBytes) const override {
        return base.freeSpace(path, outBytes);
    }
};

struct TempFixture {
    fs::path root;
    TempFixture() {
        root = fs::temp_directory_path() /
               ("gh3_install_test_" + std::to_string(getpid()) + "_" + std::to_string(rand()));
        fs::create_directories(root);
    }
    ~TempFixture() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};

static void testSha256() {
    Sha256 h;
    check(Sha256::toHex(h.finish()) ==
              "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
          "sha256 empty");
    h.reset();
    const uint8_t abc[] = {'a', 'b', 'c'};
    h.update(abc, 3);
    check(Sha256::toHex(h.finish()) ==
              "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
          "sha256 abc");
    // Multi-block streaming equivalence
    std::vector<uint8_t> big(100000);
    for (size_t i = 0; i < big.size(); ++i) big[i] = uint8_t((i * 37u + 13u) & 0xffu);
    std::string whole = hashBytes(big);
    h.reset();
    size_t pos = 0;
    size_t step = 7;
    while (pos < big.size()) {
        size_t take = std::min(step, big.size() - pos);
        h.update(big.data() + pos, take);
        pos += take;
        step = (step * 3) % 4096 + 1;
    }
    check(Sha256::toHex(h.finish()) == whole, "sha256 streaming equivalence");
}

static void testPaths() {
    check(isValidRootPath("sdmc:/switch/gh3-nx"), "valid switch root");
    check(isValidRootPath("/tmp/gh3-nx"), "valid posix root");
    check(!isValidRootPath(""), "empty root rejected");
    check(!isValidRootPath("relative/path"), "relative root rejected");
    check(!isValidRootPath("sdmc:/switch/../other"), "traversal root rejected");
    check(!isValidRootPath("sdmc:/switch\\gh3-nx"), "backslash rejected");
    check(!isValidRootPath("sdmc:/switch/gh3-nx "), "trailing space rejected");

    std::string joined;
    check(joinUnderRoot("sdmc:/switch/gh3-nx", "game/default.xex", joined) &&
              joined == "sdmc:/switch/gh3-nx/game/default.xex",
          "valid join");
    check(!joinUnderRoot("sdmc:/switch/gh3-nx", "../other/file", joined), "rel traversal rejected");
    check(!joinUnderRoot("sdmc:/switch/gh3-nx", "/etc/passwd", joined), "abs rel rejected");
    check(!isContainedInRoot("sdmc:/switch/gh3-nx", "sdmc:/switch/gh3-nx2/file"),
          "prefix confusion rejected");
    check(isSafeExecutablePath("sdmc:/switch/gh3-nx/gh3-nx.nro"), "safe exe path");
    check(!isSafeExecutablePath("sdmc:/switch/gh3-nx/gh3 nx.nro"), "space in exe rejected");
    check(!isSafeExecutablePath("sdmc:/switch/gh3-nx/gh3-nx.bin"), "non-nro exe rejected");
}

static void populateValidInstall(const fs::path& instRoot,
                                 const std::vector<uint8_t>& nroBytes,
                                 const std::vector<uint8_t>& xexBytes,
                                 const CoreDataFile* coreFiles,
                                 size_t coreCount,
                                 bool flat = false) {
    writeFile(instRoot / "gh3-nx.nro", nroBytes);
    writeText(instRoot / "gh3.toml", "gh3_renderer = \"native\"\n");
    fs::path gameRoot = flat ? instRoot : (instRoot / "game");
    writeFile(gameRoot / "default.xex", xexBytes);
    fs::path dataRoot = gameRoot / "DATA";
    for (const char* dir : kRequiredDataDirs) {
        fs::create_directories(dataRoot / dir);
    }
    for (size_t i = 0; i < coreCount; ++i) {
        writeFile(dataRoot / coreFiles[i].relPath,
                  std::vector<uint8_t>(coreFiles[i].expectedSize, 0x5a));
    }
    // Saves
    fs::path saveDir = instRoot / "gh3/B13EBABEBABEBABE/415607F7/00000001/Progress";
    writeFile(saveDir / "s000.d", std::vector<uint8_t>(64, 1));
    writeFile(saveDir / "toc.dat", std::vector<uint8_t>(32, 2));
    writeFile(saveDir / "__thumbnail.png", std::vector<uint8_t>(16, 3));
    // Achievements
    writeText(instRoot / "gh3/achievements/415607F7.toml", "[unlocked]\n");
    // 7 custom songs + merged catalog + 1 invalid dir (missing unsuffixed text pak)
    fs::path dlcDir = instRoot / "gh3/0000000000000000/415607F7/00000002";
    for (int i = 1; i <= 7; ++i) {
        fs::path pkg = dlcDir / ("custom_test_0" + std::to_string(i));
        writeFile(pkg / ("dl99900" + std::to_string(i) + "_text.pak.xen"),
                  std::vector<uint8_t>(128, 0xaa));
    }
    writeFile(dlcDir / "invalid_localized_only/dl12345_text_s.pak.xen",
              std::vector<uint8_t>(128, 0xbb));
    fs::path cacheDir = dlcDir / "_gh3ns_catalog_cache";
    writeText(cacheDir / ".manifest_sig", "gh3ns_dlc_cache_v1\n");
    writeFile(cacheDir / "dl2000000000.pak.xen", std::vector<uint8_t>(0x1200, 0x11));
    writeFile(cacheDir / "dl2000000000_text.pak.xen", std::vector<uint8_t>(0x1200, 0x22));
}

int main() {
    testSha256();
    testPaths();

    auto nroBytes = makeValidNro("0.5.0-test", 1);
    auto xexBytes = makeValidXex(0x415607F7u, 0x2C5FAD73u, 0x82136950u, 2);
    std::string nroSha = hashBytes(nroBytes);
    std::string xexSha = hashBytes(xexBytes);

    KnownXexRevision testRevs[2] = {
        {"x360-multi5", "Multi5", 0x415607F7u, 0x2C5FAD73u, 0x82136950u, xexBytes.size(),
         xexSha.c_str(), true},
        {"x360-usa-rev1", "USA Rev 1", 0x415607F7u, 0x43048167u, 0x82136AC8u, 0, "", false},
    };
    CoreDataFile testCore[2] = {
        {"COMPRESSED/PAK/qb.pak.xen", 128},
        {"SCRIPTS/ENGINE/engine_params.qb.xen", 64},
    };
    Manifest testManifest = {
        "test-1", testRevs, 2, kRequiredDataDirs,
        sizeof(kRequiredDataDirs) / sizeof(kRequiredDataDirs[0]), testCore, 2, 0, ""};

    PosixReadOnlyFs posixFs;

    // 1. Positive discovery + incremental verification + alternatives + read-only check
    {
        TempFixture fx;
        fs::path swRoot = fx.root / "switch";
        fs::path instRoot = swRoot / "gh3-nx";
        populateValidInstall(instRoot, nroBytes, xexBytes, testCore, 2);

        // Alternative flat installation + unrelated app + deep nested (must not scan deeply)
        fs::path altRoot = swRoot / "gh3-nx-alt";
        populateValidInstall(altRoot, nroBytes, xexBytes, testCore, 2, true);
        fs::create_directories(swRoot / "unrelated_app");
        writeFile(swRoot / "unrelated_app/app.nro", nroBytes);
        writeFile(swRoot / "unrelated_app/deep/gh3-nx.nro", nroBytes);

        DiscoveryConfig cfg;
        cfg.defaultRoot = instRoot.string();
        cfg.switchRoot = swRoot.string();
        Manager mgr(posixFs, testManifest);

        // Discovery classifies the local layout, while launch still checks the game data.
        auto fast = mgr.discover(cfg);
        check(fast.state == InstallState::Ready, "valid local layout is Ready");
        check(!isLaunchable(fast), "handoff still requires checking default.xex");
        check(!fast.xexHashed, "discovery has not streamed the disc executable");
        check(fast.nroNacpVersion == "0.5.0-test", "NACP version parsed");
        check(fast.customSongPackages == 7, "7 custom song packages detected");
        check(fast.mergedCatalogExists && fast.mergedCatalogValid, "merged catalog detected");
        check(fast.savesFound && fast.saveFileCount == 3 && fast.saveProfileCount == 1,
              "saves detected");
        check(fast.achievementsFileExists, "achievements detected");
        check(fast.freeSpaceKnown && fast.freeSpaceBytes > 0, "free space detected");
        check(fast.alternatives.size() == 1 && fast.alternatives[0].rootPath == altRoot.string(),
              "bounded alternative discovery finds exactly 1 alt");

        // Full incremental verification
        VerificationJob job(mgr, cfg);
        unsigned steps = 0;
        while (job.step(4096)) ++steps;
        check(steps >= 2, "disc verification ran incrementally");
        check(job.progress().percent() == 100, "progress reached 100%");
        const auto& rep = job.report();
        check(rep.state == InstallState::Ready, "verified install is Ready");
        check(rep.nroNacpVersion == "0.5.0-test" && rep.xexSha256 == xexSha,
              "NACP version is retained after checking the disc");
        check(isLaunchable(rep) && job.progress().bytesTotal == xexBytes.size(),
              "NextLoad verified only the disc executable");
        check(rep.dataCoreFilesMatched == 2 && rep.dataCoreFilesMissing == 0 &&
                  rep.dataCoreFilesSizeMismatch == 0,
              "core DATA files matched");

        // Alternative flat layout verification
        DiscoveryConfig altCfg = cfg;
        altCfg.defaultRoot = altRoot.string();
        VerificationJob altJob(mgr, altCfg);
        while (altJob.step(4096)) {}
        check(altJob.report().state == InstallState::Ready && altJob.report().flatGameLayout,
              "flat alternative layout verified");
    }

    // 2. Nonexistent installation -> NOT FOUND
    {
        TempFixture fx;
        DiscoveryConfig cfg;
        cfg.defaultRoot = (fx.root / "switch/gh3-nx").string();
        cfg.switchRoot = (fx.root / "switch").string();
        Manager mgr(posixFs, testManifest);
        auto r = mgr.discover(cfg);
        check(r.state == InstallState::NotFound && !r.rootExists, "missing install -> NotFound");
    }

    // 3. Missing NRO -> INCOMPLETE
    {
        TempFixture fx;
        fs::path inst = fx.root / "gh3-nx";
        populateValidInstall(inst, nroBytes, xexBytes, testCore, 2);
        fs::remove(inst / "gh3-nx.nro");
        DiscoveryConfig cfg{inst.string(), fx.root.string(), 64, 16, false, ""};
        Manager mgr(posixFs, testManifest);
        auto r = mgr.discover(cfg);
        check(r.state == InstallState::Incomplete && !r.nroExists, "missing NRO -> Incomplete");
    }

    // 4. Truncated NRO -> CORRUPTED
    {
        TempFixture fx;
        fs::path inst = fx.root / "gh3-nx";
        auto truncated = nroBytes;
        truncated.resize(4096);
        populateValidInstall(inst, truncated, xexBytes, testCore, 2);
        DiscoveryConfig cfg{inst.string(), fx.root.string(), 64, 16, false, ""};
        Manager mgr(posixFs, testManifest);
        auto r = mgr.discover(cfg);
        check(r.state == InstallState::Corrupted && !r.nroStructValid,
              "truncated NRO -> Corrupted");
    }

    // 5. Missing gh3.toml -> INCOMPLETE
    {
        TempFixture fx;
        fs::path inst = fx.root / "gh3-nx";
        populateValidInstall(inst, nroBytes, xexBytes, testCore, 2);
        fs::remove(inst / "gh3.toml");
        DiscoveryConfig cfg{inst.string(), fx.root.string(), 64, 16, false, ""};
        Manager mgr(posixFs, testManifest);
        auto r = mgr.discover(cfg);
        check(r.state == InstallState::Incomplete && !r.configExists,
              "missing config -> Incomplete");
    }

    // 6. Incomplete DATA (missing dir, missing core file, wrong size core file)
    {
        TempFixture fx;
        fs::path inst = fx.root / "gh3-nx";
        populateValidInstall(inst, nroBytes, xexBytes, testCore, 2);
        fs::remove_all(inst / "game/DATA/STREAMS");
        DiscoveryConfig cfg{inst.string(), fx.root.string(), 64, 16, false, ""};
        Manager mgr(posixFs, testManifest);
        check(mgr.discover(cfg).state == InstallState::Incomplete, "missing DATA dir -> Incomplete");

        fs::create_directories(inst / "game/DATA/STREAMS");
        fs::remove(inst / "game/DATA/COMPRESSED/PAK/qb.pak.xen");
        VerificationJob j1(mgr, cfg);
        while (j1.step(4096)) {}
        check(j1.report().state == InstallState::Incomplete &&
                  j1.report().dataCoreFilesMissing == 1,
              "missing core DATA file -> Incomplete");

        writeFile(inst / "game/DATA/COMPRESSED/PAK/qb.pak.xen", std::vector<uint8_t>(10, 0));
        VerificationJob j2(mgr, cfg);
        while (j2.step(4096)) {}
        check(j2.report().state == InstallState::Corrupted &&
                  j2.report().dataCoreFilesSizeMismatch == 1,
              "wrong size core DATA file -> Corrupted");
    }

    // 7. Hash mismatch on Multi5 XEX -> CORRUPTED
    {
        TempFixture fx;
        fs::path inst = fx.root / "gh3-nx";
        auto badXex = xexBytes;
        badXex[600] ^= 0xffu;
        populateValidInstall(inst, nroBytes, badXex, testCore, 2);
        DiscoveryConfig cfg{inst.string(), fx.root.string(), 64, 16, false, ""};
        Manager mgr(posixFs, testManifest);
        VerificationJob job(mgr, cfg);
        while (job.step(4096)) {}
        check(job.report().state == InstallState::Corrupted &&
                  !job.report().xexHashMatchesSupported,
              "wrong XEX hash -> Corrupted");
    }

    // 8. Unsupported XEX revision (USA Rev 1) -> UNSUPPORTED
    {
        TempFixture fx;
        fs::path inst = fx.root / "gh3-nx";
        auto rev1Xex = makeValidXex(0x415607F7u, 0x43048167u, 0x82136AC8u, 3);
        populateValidInstall(inst, nroBytes, rev1Xex, testCore, 2);
        DiscoveryConfig cfg{inst.string(), fx.root.string(), 64, 16, false, ""};
        Manager mgr(posixFs, testManifest);
        auto r = mgr.discover(cfg);
        check(r.state == InstallState::Unsupported && r.xexKnownUnsupported,
              "USA Rev 1 XEX -> Unsupported");
    }

    // 9. Compatible NROs with new content, a future version, or no NACP.
    {
        TempFixture fx;
        fs::path inst = fx.root / "gh3-nx";
        auto customNro = makeValidNro("0.5.0-local", 99, true);
        check(hashBytes(customNro) != nroSha, "custom NRO fixture has different bytes");
        populateValidInstall(inst, customNro, xexBytes, testCore, 2);
        DiscoveryConfig cfg{inst.string(), fx.root.string(), 64, 16, false, ""};
        cfg.inspectControls = true;
        Manager mgr(posixFs, testManifest);
        auto rep = mgr.discover(cfg);
        check(rep.state == InstallState::Ready && rep.supportsControlSettings,
              "custom build is recognized before disc verification");
        check(rep.controlCapabilities.guitarTap && rep.controlCapabilities.independentMotion &&
                  rep.controlCapabilities.motionSensitivity && !rep.controlCapabilities.motionStrumming,
              "capabilities come from complete option names, including split reads");

        for (auto version : {"0.5.0-local", "2.0.0-local", static_cast<const char*>(nullptr)}) {
            writeFile(inst / "gh3-nx.nro", makeValidNro(version, 99, true));
            VerificationJob job(mgr, cfg);
            while (job.step(4096)) {}
            const auto& result = job.report();
            check(result.state == InstallState::Ready && isLaunchable(result),
                  "valid local, future and versionless builds can launch");
            check(result.nroNacpVersion == (version ? version : ""),
                  "NACP version is independent of launch eligibility");
            check(result.controlCapabilities.guitarTap && result.controlCapabilities.motionSensitivity,
                  "the supported options also work without NACP");
        }

        writeFile(inst / "gh3-nx.nro", makeValidNro("2.0.0", 99));
        rep = mgr.discover(cfg);
        check(rep.state == InstallState::Ready && rep.supportsControlSettings &&
                  !rep.controlCapabilities.guitarTap && !rep.controlCapabilities.independentMotion &&
                  !rep.controlCapabilities.motionSensitivity,
              "version claims do not enable unsupported controls");
        writeFile(inst / "gh3-nx.nro", makeValidNro("1.0.2", 99, true, "GH3-NS Launcher"));
        rep = mgr.discover(cfg);
        check(rep.state == InstallState::Unsupported && !rep.supportsControlSettings && !isLaunchable(rep),
              "a launcher at the game path is incompatible");
    }

    // 10. Read errors (mid-stream I/O fault) -> VERIFICATION ERROR
    {
        TempFixture fx;
        fs::path inst = fx.root / "gh3-nx";
        populateValidInstall(inst, nroBytes, xexBytes, testCore, 2);
        FaultFs ffs;
        ffs.failReadSubstr = "default.xex";
        ffs.failReadAfterCalls = 1; // fail during SHA-256 streaming after header/first chunk
        DiscoveryConfig cfg{inst.string(), fx.root.string(), 64, 16, false, ""};
        Manager mgr(ffs, testManifest);
        VerificationJob job(mgr, cfg);
        while (job.step(4096)) {}
        check(job.report().state == InstallState::VerificationError && job.report().hadIoError,
              "mid-stream read error -> VerificationError");
    }

    // 11. Invalid paths, config escape, and symlink rejection -> VERIFICATION ERROR
    {
        TempFixture fx;
        fs::path inst = fx.root / "gh3-nx";
        populateValidInstall(inst, nroBytes, xexBytes, testCore, 2);
        Manager mgr(posixFs, testManifest);

        // Invalid root path
        DiscoveryConfig badCfg{"/tmp/../etc", fx.root.string(), 64, 16, false, ""};
        check(mgr.discover(badCfg).state == InstallState::VerificationError,
              "invalid root path -> VerificationError");

        // Config override escaping installation root
        writeText(inst / "gh3.toml", "game_data_root = \"../../outside\"\n");
        DiscoveryConfig cfg{inst.string(), fx.root.string(), 64, 16, false, ""};
        auto esc = mgr.discover(cfg);
        check(esc.state == InstallState::VerificationError && esc.pathEscapeDetected,
              "config escape -> VerificationError");

        // Restore valid config and replace NRO with symlink pointing outside
        writeText(inst / "gh3.toml", "gh3_renderer = \"native\"\n");
        fs::path outside = fx.root / "outside.nro";
        writeFile(outside, nroBytes);
        fs::remove(inst / "gh3-nx.nro");
        fs::create_symlink(outside, inst / "gh3-nx.nro");
        auto sym = mgr.discover(cfg);
        check(sym.state == InstallState::VerificationError &&
                  sym.lastFsError == FsError::SymlinkRejected,
              "symlink NRO -> VerificationError");
    }

    // 12. Cancellation (synchronous mid-hash + background worker thread)
    {
        TempFixture fx;
        fs::path inst = fx.root / "gh3-nx";
        populateValidInstall(inst, nroBytes, xexBytes, testCore, 2);
        DiscoveryConfig cfg{inst.string(), fx.root.string(), 64, 16, false, ""};
        Manager mgr(posixFs, testManifest);

        VerificationJob job(mgr, cfg);
        check(job.step(4096), "discover step");
        check(job.step(4096), "first hash chunk");
        job.cancel();
        check(!job.step(4096), "cancelled job stops immediately");
        check(job.progress().phase == VerificationPhase::Cancelled, "phase is Cancelled");
        check(job.report().wasCancelled && !isLaunchable(job.report()),
              "a cancelled job cannot hand off to the runtime");

        // Background worker test
        VerificationWorker worker;
        check(worker.start(mgr, cfg), "worker start");
        while (!worker.hasFinished()) {
            usleep(1000);
        }
        InstallationReport out;
        check(worker.takeResult(out), "worker takeResult");
        check(out.state == InstallState::Ready, "worker completed Ready");
    }

    std::puts("install_tests: ALL PASS");
    return 0;
}
