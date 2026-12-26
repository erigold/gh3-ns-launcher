#include "songs/manager.hpp"
#include "songs/transfer_server.hpp"
#include <arpa/inet.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>
#include <zlib.h>

namespace fs = std::filesystem;
using namespace songs;

namespace {

void wrBe32(std::vector<uint8_t> &out, uint32_t v) {
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>(v & 0xFF));
}

void patchBe32(std::vector<uint8_t> &out, size_t pos, uint32_t v) {
    out[pos + 0] = static_cast<uint8_t>((v >> 24) & 0xFF);
    out[pos + 1] = static_cast<uint8_t>((v >> 16) & 0xFF);
    out[pos + 2] = static_cast<uint8_t>((v >> 8) & 0xFF);
    out[pos + 3] = static_cast<uint8_t>(v & 0xFF);
}

void wrLe16(std::vector<uint8_t> &out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

void wrLe32(std::vector<uint8_t> &out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
}

std::vector<uint8_t> buildMinimalPak(const std::vector<uint8_t> &qb) {
    std::vector<uint8_t> out(0x1000, 0);
    // Entry 0: .qb at offset 0x1000
    patchBe32(out, 0, qbKeyCrc(".qb"));
    patchBe32(out, 4, 0x1000u);
    patchBe32(out, 8, static_cast<uint32_t>(qb.size()));
    // Entry 1: .last
    patchBe32(out, 32, qbKeyCrc(".last"));
    patchBe32(out, 36, 0x1000u + static_cast<uint32_t>(qb.size()));
    patchBe32(out, 40, 4u);
    out.insert(out.end(), qb.begin(), qb.end());
    out.insert(out.end(), 4, 0xAB);
    return out;
}

std::vector<uint8_t> buildEmptyQb() {
    std::vector<uint8_t> qb(28, 0);
    patchBe32(qb, 4, 28);
    qb[8] = 0x1C;
    return qb;
}

// Build a real GH3 download_songlist_props text PAK for tests
std::vector<uint8_t> buildTextPak(const std::string &songId, const std::string &title,
                                  const std::string &artist, const std::string &year) {
    std::vector<uint8_t> qb(28, 0);
    qb[8] = 0x1C;
    // Section header: kTypeStruct (0x0A) for download_songlist_props
    qb.push_back(0x00);
    qb.push_back(0x20);
    qb.push_back(0x0A);
    qb.push_back(0x00);
    wrBe32(qb, qbKeyCrc("download_songlist_props"));
    wrBe32(qb, qbKeyCrc("test.qb"));
    size_t outerPtrPos = qb.size();
    wrBe32(qb, 0);
    wrBe32(qb, 0);

    // Outer struct header
    patchBe32(qb, outerPtrPos, static_cast<uint32_t>(qb.size()));
    qb.insert(qb.end(), {0x00, 0x00, 0x01, 0x00});
    size_t firstItemPos = qb.size();
    wrBe32(qb, 0);

    // Outer item 0: song sub-struct
    patchBe32(qb, firstItemPos, static_cast<uint32_t>(qb.size()));
    qb.insert(qb.end(), {0x00, 0x8A, 0x00, 0x00}); // kTypeStruct
    wrBe32(qb, qbKeyCrc(songId));
    size_t songStructPtr = qb.size();
    wrBe32(qb, 0);
    wrBe32(qb, 0); // next = 0

    // Inner song struct header
    patchBe32(qb, songStructPtr, static_cast<uint32_t>(qb.size()));
    qb.insert(qb.end(), {0x00, 0x00, 0x01, 0x00});
    size_t prevNext = qb.size();
    wrBe32(qb, 0);

    auto pad4 = [&]() {
        while (qb.size() % 4 != 0) qb.push_back(0);
    };

    auto addAscii = [&](const char *keyName, const std::string &val) {
        if (val.empty()) return;
        patchBe32(qb, prevNext, static_cast<uint32_t>(qb.size()));
        qb.insert(qb.end(), {0x00, 0x83, 0x00, 0x00}); // kTypeString
        wrBe32(qb, qbKeyCrc(keyName));
        size_t sPtr = qb.size();
        wrBe32(qb, 0);
        prevNext = qb.size();
        wrBe32(qb, 0);
        patchBe32(qb, sPtr, static_cast<uint32_t>(qb.size()));
        qb.insert(qb.end(), val.begin(), val.end());
        qb.push_back(0);
        pad4();
    };

    auto addWide = [&](const char *keyName, const std::string &val) {
        if (val.empty()) return;
        patchBe32(qb, prevNext, static_cast<uint32_t>(qb.size()));
        qb.insert(qb.end(), {0x00, 0x84, 0x00, 0x00}); // kTypeStringW
        wrBe32(qb, qbKeyCrc(keyName));
        size_t sPtr = qb.size();
        wrBe32(qb, 0);
        prevNext = qb.size();
        wrBe32(qb, 0);
        patchBe32(qb, sPtr, static_cast<uint32_t>(qb.size()));
        for (unsigned char c : val) {
            qb.push_back(0);
            qb.push_back(c);
        }
        qb.push_back(0);
        qb.push_back(0);
        pad4();
    };

    addAscii("name", songId);
    addWide("title", title);
    addWide("artist", artist);
    addWide("year", year);

    patchBe32(qb, 4, static_cast<uint32_t>(qb.size()));
    return buildMinimalPak(qb);
}

void writeBytes(const fs::path &p, const std::vector<uint8_t> &b) {
    fs::create_directories(p.parent_path());
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char *>(b.data()), static_cast<std::streamsize>(b.size()));
}

void createSongDir(const fs::path &dlcRoot, const std::string &dirName, const std::string &dlName,
                   const std::string &songId, const std::string &title, const std::string &artist,
                   const std::string &year = ", 2026") {
    fs::path d = dlcRoot / dirName;
    fs::create_directories(d);
    auto basePak = buildMinimalPak(buildEmptyQb());
    auto textPak = buildTextPak(songId, title, artist, year);
    writeBytes(d / (dlName + ".pak.xen"), basePak);
    writeBytes(d / (dlName + "_text.pak.xen"), textPak);
    writeBytes(d / (dlName + "_text_f.pak.xen"), textPak);
    writeBytes(d / (dlName + "_text_g.pak.xen"), textPak);
    writeBytes(d / (dlName + "_text_i.pak.xen"), textPak);
    writeBytes(d / (dlName + "_text_s.pak.xen"), textPak);
    writeBytes(d / (songId + "_song.pak.xen"), basePak);
    writeBytes(d / (songId + ".fsb.xen"), std::vector<uint8_t>(256, 0x42));
    writeBytes(d / (songId + ".dat.xen"), std::vector<uint8_t>(88, 0x11));
}

struct ZipInput {
    std::string name;
    std::vector<uint8_t> data;
    bool deflate = true;
};

std::vector<uint8_t> buildZip(const std::vector<ZipInput> &items) {
    std::vector<uint8_t> out;
    struct CdRec {
        std::string name;
        uint16_t method;
        uint32_t crc;
        uint32_t comp;
        uint32_t uncomp;
        uint32_t lhoff;
    };
    std::vector<CdRec> cds;

    for (const auto &it : items) {
        uint32_t crc = static_cast<uint32_t>(
            crc32(0L, it.data.empty() ? Z_NULL : it.data.data(), static_cast<uInt>(it.data.size())));
        std::vector<uint8_t> payload;
        uint16_t method = 0;
        if (it.deflate && !it.data.empty()) {
            z_stream zs{};
            assert(deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8,
                                Z_DEFAULT_STRATEGY) == Z_OK);
            payload.resize(deflateBound(&zs, static_cast<uLong>(it.data.size())) + 64);
            zs.next_in = const_cast<Bytef *>(it.data.data());
            zs.avail_in = static_cast<uInt>(it.data.size());
            zs.next_out = payload.data();
            zs.avail_out = static_cast<uInt>(payload.size());
            assert(deflate(&zs, Z_FINISH) == Z_STREAM_END);
            payload.resize(zs.total_out);
            deflateEnd(&zs);
            method = 8;
        } else {
            payload = it.data;
            method = 0;
        }
        uint32_t lhoff = static_cast<uint32_t>(out.size());
        wrLe32(out, 0x04034B50u);
        wrLe16(out, 20);
        wrLe16(out, 0);
        wrLe16(out, method);
        wrLe16(out, 0);
        wrLe16(out, 0);
        wrLe32(out, crc);
        wrLe32(out, static_cast<uint32_t>(payload.size()));
        wrLe32(out, static_cast<uint32_t>(it.data.size()));
        wrLe16(out, static_cast<uint16_t>(it.name.size()));
        wrLe16(out, 0);
        out.insert(out.end(), it.name.begin(), it.name.end());
        out.insert(out.end(), payload.begin(), payload.end());
        cds.push_back(CdRec{it.name, method, crc, static_cast<uint32_t>(payload.size()),
                            static_cast<uint32_t>(it.data.size()), lhoff});
    }

    uint32_t cdStart = static_cast<uint32_t>(out.size());
    for (const auto &c : cds) {
        wrLe32(out, 0x02014B50u);
        wrLe16(out, 20);
        wrLe16(out, 20);
        wrLe16(out, 0);
        wrLe16(out, c.method);
        wrLe16(out, 0);
        wrLe16(out, 0);
        wrLe32(out, c.crc);
        wrLe32(out, c.comp);
        wrLe32(out, c.uncomp);
        wrLe16(out, static_cast<uint16_t>(c.name.size()));
        wrLe16(out, 0);
        wrLe16(out, 0);
        wrLe16(out, 0);
        wrLe16(out, 0);
        wrLe32(out, 0);
        wrLe32(out, c.lhoff);
        out.insert(out.end(), c.name.begin(), c.name.end());
    }
    uint32_t cdSize = static_cast<uint32_t>(out.size()) - cdStart;
    wrLe32(out, 0x06054B50u);
    wrLe16(out, 0);
    wrLe16(out, 0);
    wrLe16(out, static_cast<uint16_t>(cds.size()));
    wrLe16(out, static_cast<uint16_t>(cds.size()));
    wrLe32(out, cdSize);
    wrLe32(out, cdStart);
    wrLe16(out, 0);
    return out;
}

std::vector<uint8_t> buildValidSongZip(const std::string &prefixDir, const std::string &dlName,
                                       const std::string &songId, const std::string &title,
                                       const std::string &artist) {
    auto basePak = buildMinimalPak(buildEmptyQb());
    auto textPak = buildTextPak(songId, title, artist, ", 2026");
    std::string p = prefixDir.empty() ? "" : (prefixDir + "/");
    return buildZip({
        {p + dlName + ".pak.xen", basePak, true},
        {p + dlName + "_text.pak.xen", textPak, true},
        {p + dlName + "_text_f.pak.xen", textPak, true},
        {p + dlName + "_text_g.pak.xen", textPak, true},
        {p + dlName + "_text_i.pak.xen", textPak, true},
        {p + dlName + "_text_s.pak.xen", textPak, true},
        {p + songId + "_song.pak.xen", basePak, true},
        {p + songId + ".fsb.xen", std::vector<uint8_t>(512, 0x5A), false},
        {p + songId + ".dat.xen", std::vector<uint8_t>(88, 0x33), true},
    });
}

std::string httpRaw(uint16_t port, const std::string &rawReq, bool truncateHalf = false) {
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    assert(fd >= 0);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    if (::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return "CONNECT_FAILED";
    }
    size_t toSend = truncateHalf ? (rawReq.size() / 2) : rawReq.size();
    size_t sent = 0;
    while (sent < toSend) {
        ssize_t n = ::send(fd, rawReq.data() + sent, toSend - sent, 0);
        if (n <= 0) break;
        sent += static_cast<size_t>(n);
    }
    if (truncateHalf) {
        ::close(fd);
        return "TRUNCATED";
    }
    std::string resp;
    char buf[2048];
    for (;;) {
        ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) break;
        resp.append(buf, static_cast<size_t>(n));
    }
    ::close(fd);
    return resp;
}

// Fault-injecting wrapper for partial deletion & insufficient space tests
class FaultSongFs final : public SongFs {
  public:
    bool forceLowSpace = false;
    int failRemoveAfter = -1;
    int removeCalls = 0;

    install::StatInfo stat(const std::string &path) const override { return base_.stat(path); }
    install::FsError listDir(const std::string &path, std::vector<install::DirEntry> &out,
                             size_t maxEntries) const override {
        return base_.listDir(path, out, maxEntries);
    }
    install::FsError readFile(const std::string &path, size_t maxBytes,
                              std::vector<uint8_t> &out) const override {
        return base_.readFile(path, maxBytes, out);
    }
    install::FsError freeSpace(const std::string &path, uint64_t &outBytes) const override {
        if (forceLowSpace) {
            outBytes = 1024;
            return install::FsError::Ok;
        }
        return base_.freeSpace(path, outBytes);
    }
    install::FsError makeDir(const std::string &path) override { return base_.makeDir(path); }
    install::FsError removeFile(const std::string &path) override {
        ++removeCalls;
        if (failRemoveAfter >= 0 && removeCalls > failRemoveAfter) {
            return install::FsError::IoError;
        }
        return base_.removeFile(path);
    }
    install::FsError removeEmptyDir(const std::string &path) override {
        return base_.removeEmptyDir(path);
    }
    install::FsError renamePath(const std::string &from, const std::string &to) override {
        return base_.renamePath(from, to);
    }

  private:
    PosixSongFs base_;
};

} // namespace

int main() {
    fs::path root = fs::temp_directory_path() / ("gh3_songs_test_" + std::to_string(::getpid()));
    fs::remove_all(root);
    fs::create_directories(root);
    fs::path userRoot = root / "gh3";
    fs::path dlcRoot = userRoot / kDlcRelativePath;
    fs::path saveDir = userRoot / "B13EBABEBABEBABE/415607F7/00000001/Progress";
    fs::create_directories(saveDir);
    writeBytes(saveDir / "s000.d", std::vector<uint8_t>(64, 0xEE));

    PosixSongFs pfs;
    SongManager mgr(pfs, userRoot.string());

    // 1. Empty library
    {
        auto lib = mgr.listSongs();
        assert(lib.error == SongError::Ok);
        assert(lib.songs.empty());
    }

    // 2. Multiple songs + incomplete metadata + catalog cache ignored
    {
        createSongDir(dlcRoot, "song_beta", "dl2001", "song_beta", "Beta Anthem", "The Betas", ", 2007");
        createSongDir(dlcRoot, "song_alpha", "dl2002", "song_alpha", "Alpha Riff", "Alpha Band", ", 1999");
        createSongDir(dlcRoot, "song_nometa", "dl2003", "song_nometa", "", "", "");
        // Protected merged cache must be ignored by listSongs
        createSongDir(dlcRoot, kCatalogCacheDir, "dl2000000000", "merged", "Merged", "Cache");
        // Non-package folder must be skipped
        fs::create_directories(dlcRoot / "random_dir");
        writeBytes(dlcRoot / "random_dir/readme.txt", {1, 2, 3});

        auto lib = mgr.listSongs();
        assert(lib.error == SongError::Ok);
        assert(lib.songs.size() == 3);
        // Sorted by title: Alpha Riff, Beta Anthem, Unknown Title
        assert(lib.songs[0].title == "Alpha Riff" && lib.songs[0].artist == "Alpha Band" &&
               lib.songs[0].year == "1999");
        assert(lib.songs[1].title == "Beta Anthem" && lib.songs[1].year == "2007");
        assert(lib.songs[2].title == "Unknown Title" && lib.songs[2].artist == "Unknown Artist");
        assert(lib.skippedDirs >= 1);
    }

    // 3. Unsafe deletion paths & protected directory rejection
    {
        assert(mgr.deleteSong("../Progress").error == SongError::UnsafePath);
        assert(mgr.deleteSong("song_alpha/sub").error == SongError::UnsafePath);
        assert(mgr.deleteSong(kCatalogCacheDir).error == SongError::ProtectedDirectory);
        assert(mgr.deleteSong("random_dir").error == SongError::NotAPackage);
        assert(mgr.deleteSong("nonexistent").error == SongError::NotFound);
        assert(fs::exists(dlcRoot / kCatalogCacheDir));
        assert(fs::exists(saveDir / "s000.d"));
    }

    // 4. Clean direct deletion preserves unrelated packages, catalog cache, and save
    {
        auto del = mgr.deleteSong("song_beta");
        assert(del.error == SongError::Ok);
        assert(del.filesDeleted == 9 && del.dirRemoved);
        assert(!fs::exists(dlcRoot / "song_beta"));
        assert(fs::exists(dlcRoot / "song_alpha"));
        assert(fs::exists(dlcRoot / kCatalogCacheDir));
        assert(fs::exists(saveDir / "s000.d"));
    }

    // 5. Partial deletion fault injection
    {
        FaultSongFs ffs;
        ffs.failRemoveAfter = 2;
        SongManager fmgr(ffs, userRoot.string());
        auto del = fmgr.deleteSong("song_nometa");
        assert(del.error == SongError::PartialDelete);
        assert(del.filesDeleted == 2 && del.filesRemaining > 0 && !del.dirRemoved);
        // Clean up the partially deleted fixture
        fs::remove_all(dlcRoot / "song_nometa");
    }

    // 6. ZIP validation negative cases: traversal, bad structure, duplicates, insufficient space
    {
        // Traversal in ZIP
        auto badTrav = buildZip({{"../evil.xen", {1, 2, 3, 4}, false}});
        fs::path zBad = root / "bad_trav.zip";
        writeBytes(zBad, badTrav);
        assert(mgr.validateAndInstallZip(zBad.string()).error == SongError::UnsafePath);

        // Incomplete package (missing audio)
        auto incomplete = buildZip({{"dl3001.pak.xen", buildMinimalPak(buildEmptyQb()), true}});
        fs::path zInc = root / "incomplete.zip";
        writeBytes(zInc, incomplete);
        assert(mgr.validateAndInstallZip(zInc.string()).error == SongError::InvalidPackageStructure);

        // Duplicate songId / folder (song_alpha already installed)
        auto dup = buildValidSongZip("song_alpha", "dl9001", "song_alpha", "Alpha Dup", "Dup");
        fs::path zDup = root / "dup.zip";
        writeBytes(zDup, dup);
        assert(mgr.validateAndInstallZip(zDup.string()).error == SongError::DuplicatePackage);

        // Duplicate dlName with different folder
        auto dupDl = buildValidSongZip("song_other", "dl2002", "song_other", "Other", "Band");
        fs::path zDupDl = root / "dup_dl.zip";
        writeBytes(zDupDl, dupDl);
        assert(mgr.validateAndInstallZip(zDupDl.string()).error == SongError::DuplicateSongId);

        // Insufficient space
        FaultSongFs lowFs;
        lowFs.forceLowSpace = true;
        SongManager lowMgr(lowFs, userRoot.string());
        auto goodZip = buildValidSongZip("song_gamma", "dl3005", "song_gamma", "Gamma Track", "Gamma");
        fs::path zGood = root / "gamma.zip";
        writeBytes(zGood, goodZip);
        assert(lowMgr.validateAndInstallZip(zGood.string()).error == SongError::InsufficientSpace);
        assert(!fs::exists(dlcRoot / "song_gamma"));
    }

    // 7. Wireless TransferServer: GET /, unauthorized 403, invalid path 404, bad method 405,
    //    interrupted upload cleanup, valid upload install, duplicate 409, clean shutdown
    {
        TransferServer srv(mgr);
        TransferConfig cfg;
        cfg.bindLoopbackOnly = true;
        cfg.preferredPort = 0; // ephemeral
        cfg.fixedSessionCode = "654321";
        assert(srv.start(cfg));
        auto st = srv.status();
        assert(st.running && st.port > 0 && st.sessionCode == "654321");

        // GET / returns HTML page
        std::string rGet = httpRaw(st.port, "GET / HTTP/1.1\r\nHost: localhost\r\n\r\n");
        assert(rGet.find("200 OK") != std::string::npos);
        assert(rGet.find("GH3-NS Song Transfer") != std::string::npos);

        // Unauthorized path /etc/passwd -> 404
        std::string r404 = httpRaw(st.port, "GET /etc/passwd HTTP/1.1\r\nHost: localhost\r\n\r\n");
        assert(r404.find("404 Not Found") != std::string::npos);

        // Disallowed method DELETE /upload -> 405
        std::string r405 = httpRaw(st.port, "DELETE /upload HTTP/1.1\r\nHost: localhost\r\n\r\n");
        assert(r405.find("405 Method Not Allowed") != std::string::npos);

        // Wrong session code -> 403
        auto zipData = buildValidSongZip("song_delta", "dl4001", "song_delta", "Delta Solo", "Delta Artist");
        std::string badAuth =
            "POST /upload HTTP/1.1\r\nHost: localhost\r\nX-Session-Code: 000000\r\n"
            "Content-Length: " + std::to_string(zipData.size()) + "\r\n\r\n" +
            std::string(reinterpret_cast<const char *>(zipData.data()), zipData.size());
        std::string r403 = httpRaw(st.port, badAuth);
        assert(r403.find("403 Forbidden") != std::string::npos);
        assert(!fs::exists(dlcRoot / "song_delta"));

        // Interrupted transfer (client disconnects mid-body)
        std::string goodReq =
            "POST /upload HTTP/1.1\r\nHost: localhost\r\nX-Session-Code: 654321\r\n"
            "Content-Length: " + std::to_string(zipData.size()) + "\r\n\r\n" +
            std::string(reinterpret_cast<const char *>(zipData.data()), zipData.size());
        httpRaw(st.port, goodReq, true);
        usleep(150000);
        assert(!fs::exists(dlcRoot / "song_delta"));
        assert(!fs::exists(userRoot / kTransferTempDir / "incoming_song.zip"));

        // Valid transfer installs song atomically
        std::string r200 = httpRaw(st.port, goodReq, false);
        assert(r200.find("200 OK") != std::string::npos);
        assert(r200.find("Delta Solo") != std::string::npos);
        assert(fs::exists(dlcRoot / "song_delta/dl4001_text.pak.xen"));
        assert(srv.status().installedCount == 1);

        // Duplicate transfer returns 409 Conflict without overwriting
        std::string r409 = httpRaw(st.port, goodReq, false);
        assert(r409.find("409 Conflict") != std::string::npos);

        // Shutdown closes socket & cleans temp directory
        srv.stop();
        assert(!srv.isRunning());
        assert(httpRaw(st.port, "GET / HTTP/1.1\r\nHost: localhost\r\n\r\n") == "CONNECT_FAILED");
        assert(!fs::exists(userRoot / kTransferTempDir));
    }

    // 8. Real Switch converted package verification (if local test song exists)
    {
        fs::path realSong = "/Users/erickhernandezgutierrez/Developer/GH3-NS/gh3-ns-installer/.local/song/cli_out";
        if (fs::exists(realSong / "dl1450033576_text.pak.xen")) {
            std::ifstream f(realSong / "dl1450033576_text.pak.xen", std::ios::binary);
            std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), {});
            auto meta = parseSongMetadataFromPak(bytes.data(), bytes.size());
            assert(meta.valid);
            assert(meta.title == "Synthetic Riff");
            assert(meta.artist == "Synth Unit");
            assert(meta.year == "2026");
            assert(meta.songId == "ch_syntheticrif_8caac1e7");
            std::cout << "Verified real converted song metadata: " << meta.title << " - "
                      << meta.artist << " (" << meta.year << ") [" << meta.songId << "]\n";
        }
    }

    fs::remove_all(root);
    std::cout << "ALL SONG MANAGER & WIRELESS TRANSFER TESTS PASSED\n";
    return 0;
}
