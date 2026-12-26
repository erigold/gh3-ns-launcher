#include "achievements/manager.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <map>
#include <set>

namespace achievements {
namespace {

constexpr size_t kMaxTomlBytes = 512u * 1024u;

std::string trim(std::string_view s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n'))
        --b;
    return std::string(s.substr(a, b - a));
}

// Strip unquoted trailing '#' comment from a TOML line.
std::string stripComment(std::string_view line) {
    bool inBasic = false;
    bool inLiteral = false;
    bool escaped = false;
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (inBasic) {
            if (escaped) {
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == '"') {
                inBasic = false;
            }
        } else if (inLiteral) {
            if (c == '\'') inLiteral = false;
        } else {
            if (c == '"') {
                inBasic = true;
            } else if (c == '\'') {
                inLiteral = true;
            } else if (c == '#') {
                return std::string(line.substr(0, i));
            }
        }
    }
    return std::string(line);
}

bool hexVal(char c, uint32_t& out) {
    if (c >= '0' && c <= '9') {
        out = static_cast<uint32_t>(c - '0');
        return true;
    }
    if (c >= 'a' && c <= 'f') {
        out = 10u + static_cast<uint32_t>(c - 'a');
        return true;
    }
    if (c >= 'A' && c <= 'F') {
        out = 10u + static_cast<uint32_t>(c - 'A');
        return true;
    }
    return false;
}

bool parseTomlString(std::string_view raw, std::string& out) {
    out.clear();
    std::string s = trim(raw);
    if (s.size() < 2) return false;
    if (s.front() == '\'') {
        if (s.back() != '\'') return false;
        out = s.substr(1, s.size() - 2);
        return true;
    }
    if (s.front() != '"' || s.back() != '"') return false;
    for (size_t i = 1; i + 1 < s.size(); ++i) {
        char c = s[i];
        if (c == '"') return false; // unescaped interior quote
        if (c != '\\') {
            out.push_back(c);
            continue;
        }
        if (i + 2 >= s.size()) return false;
        char esc = s[++i];
        switch (esc) {
        case '"': out.push_back('"'); break;
        case '\\': out.push_back('\\'); break;
        case 'b': out.push_back('\b'); break;
        case 'f': out.push_back('\f'); break;
        case 'n': out.push_back(' '); break;
        case 'r': break;
        case 't': out.push_back(' '); break;
        case 'u': {
            if (i + 4 >= s.size() - 1) return false;
            uint32_t cp = 0;
            for (int k = 0; k < 4; ++k) {
                uint32_t d = 0;
                if (!hexVal(s[++i], d)) return false;
                cp = (cp << 4) | d;
            }
            if (cp >= 0x20u && cp < 0x7Fu) {
                out.push_back(static_cast<char>(cp));
            } else if (cp >= 0x80u && cp < 0x800u) {
                out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
                out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
            } else if (cp >= 0x800u) {
                out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
                out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
                out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
            }
            break;
        }
        default:
            return false;
        }
    }
    return true;
}

bool parseNonNegInt64(std::string_view raw, int64_t& out) {
    std::string s = trim(raw);
    if (s.empty()) return false;
    uint64_t acc = 0;
    for (char c : s) {
        if (c == '_') continue;
        if (c < '0' || c > '9') return false;
        uint64_t d = static_cast<uint64_t>(c - '0');
        if (acc > (static_cast<uint64_t>(INT64_MAX) - d) / 10u) return false;
        acc = acc * 10u + d;
    }
    out = static_cast<int64_t>(acc);
    return true;
}

bool parseUint32Strict(std::string_view raw, uint32_t& out) {
    int64_t v = 0;
    if (!parseNonNegInt64(raw, v) || v < 0 || v > static_cast<int64_t>(UINT32_MAX)) return false;
    out = static_cast<uint32_t>(v);
    return true;
}

bool isHex8(std::string_view s) {
    if (s.size() != 8) return false;
    for (unsigned char c : s) {
        if (!std::isxdigit(c)) return false;
    }
    return true;
}

install::FsError readTextFile(const install::ReadOnlyFs& fs, const std::string& path,
                              std::string& out) {
    out.clear();
    auto st = fs.stat(path);
    if (st.error != install::FsError::Ok) return st.error;
    if (!st.isFile) return install::FsError::NotFile;
    if (st.size > kMaxTomlBytes) return install::FsError::IoError;
    std::unique_ptr<install::ReadHandle> h;
    auto err = fs.openRead(path, h);
    if (err != install::FsError::Ok || !h) return err;
    out.resize(static_cast<size_t>(st.size));
    size_t off = 0;
    while (off < out.size()) {
        size_t chunk = 0;
        err = h->read(reinterpret_cast<uint8_t*>(out.data() + off), out.size() - off, chunk);
        if (err != install::FsError::Ok) {
            out.clear();
            return err;
        }
        if (chunk == 0) break;
        off += chunk;
    }
    if (off != out.size()) {
        out.clear();
        return install::FsError::IoError;
    }
    return install::FsError::Ok;
}

struct ParsedNames {
    bool valid = false;
    bool hadDuplicates = false;
    std::string titleId;
    std::vector<AchievementItem> entries;
};

struct RawEntry {
    bool hasId = false;
    bool hasGamerscore = false;
    bool hasFlags = false;
    uint32_t id = 0;
    uint32_t gamerscore = 0;
    uint32_t flags = kFlagShowUnachieved;
    std::map<std::string, std::string> labels;
    std::map<std::string, std::string> descs;
    std::map<std::string, std::string> lockeds;
};

std::string pickEnglishOrAny(const std::map<std::string, std::string>& m) {
    auto it = m.find("english");
    if (it != m.end() && !it->second.empty()) return it->second;
    for (const auto& kv : m) {
        if (!kv.second.empty()) return kv.second;
    }
    return {};
}

ParsedNames parseNamesToml(std::string_view text) {
    ParsedNames out{};
    if (text.empty()) return out;

    std::vector<RawEntry> raws;
    bool inEntry = false;
    bool inUnsupportedSection = false;
    size_t pos = 0;

    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        std::string_view rawLine =
            (nl == std::string_view::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
        pos = (nl == std::string_view::npos) ? text.size() + 1 : nl + 1;

        std::string line = trim(stripComment(rawLine));
        if (line.empty()) continue;

        if (line.front() == '[') {
            if (line == "[[achievements]]") {
                raws.emplace_back();
                inEntry = true;
                inUnsupportedSection = false;
                continue;
            }
            if (line.back() != ']') return out; // malformed header
            inEntry = false;
            inUnsupportedSection = true;
            continue;
        }

        size_t eq = line.find('=');
        if (eq == std::string::npos) return out; // invalid TOML line
        std::string key = trim(line.substr(0, eq));
        std::string val = trim(line.substr(eq + 1));
        if (key.empty() || val.empty()) return out;

        if (!inEntry) {
            if (inUnsupportedSection) continue;
            if (key == "title_id") {
                std::string tid;
                if (!parseTomlString(val, tid) || !isHex8(tid)) return out;
                out.titleId = tid;
            } else {
                // Validate basic value syntax (string, int, bool) for unknown top-level keys
                std::string dummyS;
                int64_t dummyI = 0;
                if (!parseTomlString(val, dummyS) && !parseNonNegInt64(val, dummyI) &&
                    val != "true" && val != "false") {
                    return out;
                }
            }
            continue;
        }

        RawEntry& cur = raws.back();
        if (key == "id") {
            uint32_t id = 0;
            if (!parseUint32Strict(val, id)) return out;
            cur.id = id;
            cur.hasId = true;
        } else if (key == "gamerscore") {
            uint32_t gs = 0;
            if (!parseUint32Strict(val, gs)) return out;
            cur.gamerscore = gs;
            cur.hasGamerscore = true;
        } else if (key == "flags") {
            uint32_t fl = 0;
            if (!parseUint32Strict(val, fl)) return out;
            cur.flags = fl;
            cur.hasFlags = true;
        } else if (key.compare(0, 6, "label_") == 0) {
            std::string s;
            if (!parseTomlString(val, s)) return out;
            cur.labels[key.substr(6)] = std::move(s);
        } else if (key.compare(0, 12, "description_") == 0) {
            std::string s;
            if (!parseTomlString(val, s)) return out;
            cur.descs[key.substr(12)] = std::move(s);
        } else if (key.compare(0, 7, "locked_") == 0) {
            std::string s;
            if (!parseTomlString(val, s)) return out;
            cur.lockeds[key.substr(7)] = std::move(s);
        } else {
            // Accept optional extra keys (e.g. image_id, label) if syntactically valid
            std::string s;
            int64_t iv = 0;
            if (parseTomlString(val, s)) {
                if (key == "label") cur.labels["english"] = std::move(s);
                else if (key == "description") cur.descs["english"] = std::move(s);
                else if (key == "unachieved_description") cur.lockeds["english"] = std::move(s);
            } else if (!parseNonNegInt64(val, iv) && val != "true" && val != "false") {
                return out;
            }
        }
    }

    if (raws.empty()) return out;

    std::set<uint32_t> seen;
    for (const auto& r : raws) {
        if (!r.hasId) continue;
        if (!seen.insert(r.id).second) {
            out.hadDuplicates = true;
            continue;
        }
        AchievementItem item{};
        item.id = r.id;
        item.gamerscore = r.gamerscore;
        item.flags = r.hasFlags ? r.flags : kFlagShowUnachieved;
        item.hasFlags = r.hasFlags;
        item.isSecret = r.hasFlags && ((r.flags & kFlagShowUnachieved) == 0u);
        item.label = pickEnglishOrAny(r.labels);
        item.description = pickEnglishOrAny(r.descs);
        item.lockedDescription = pickEnglishOrAny(r.lockeds);
        if (item.label.empty() || (!item.isSecret && item.description.empty())) {
            item.incompleteMetadata = true;
        }
        out.entries.push_back(std::move(item));
    }

    out.valid = !out.entries.empty();
    return out;
}

struct ParsedProgress {
    bool valid = false;
    bool legacyFormat = false;
    std::map<uint32_t, int64_t> unlocked; // id -> unix seconds (0 if unknown)
};

ParsedProgress parseProgressToml(std::string_view text) {
    ParsedProgress out{};
    bool hasSection = false;
    uint32_t curId = 0;
    bool inUnlockedTable = false;
    bool sawAnySyntax = false;
    size_t pos = 0;

    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        std::string_view rawLine =
            (nl == std::string_view::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
        pos = (nl == std::string_view::npos) ? text.size() + 1 : nl + 1;

        std::string line = trim(stripComment(rawLine));
        if (line.empty()) continue;
        sawAnySyntax = true;

        if (line.front() == '[') {
            if (line.back() != ']') return out;
            std::string sec = trim(line.substr(1, line.size() - 2));
            if (sec == "unlocked") {
                hasSection = false;
                inUnlockedTable = true;
                continue;
            }
            if (sec.compare(0, 9, "unlocked.") == 0) {
                std::string idPart = trim(sec.substr(9));
                uint32_t id = 0;
                if (!parseUint32Strict(idPart, id)) return out;
                curId = id;
                hasSection = true;
                inUnlockedTable = false;
                if (out.unlocked.find(curId) == out.unlocked.end()) {
                    out.unlocked[curId] = 0;
                }
                continue;
            }
            // Unknown table header -> reject unsupported structure cleanly
            return out;
        }

        size_t eq = line.find('=');
        if (eq == std::string::npos) return out;
        std::string key = trim(line.substr(0, eq));
        std::string val = trim(line.substr(eq + 1));
        if (key.empty() || val.empty()) return out;

        if (hasSection) {
            if (key == "filetime") {
                int64_t ft = 0;
                if (!parseNonNegInt64(val, ft)) return out;
                out.unlocked[curId] = AchievementsManager::filetimeToUnix(ft);
            } else {
                // Reject garbage in entry
                int64_t dummyI = 0;
                std::string dummyS;
                if (!parseNonNegInt64(val, dummyI) && !parseTomlString(val, dummyS) &&
                    val != "true" && val != "false") {
                    return out;
                }
            }
        } else if (!inUnlockedTable && key == "unlocked" && val.front() == '[' &&
                   val.back() == ']') {
            // Legacy rexglue format: unlocked = [35, 36, 46]
            out.legacyFormat = true;
            std::string inner = trim(val.substr(1, val.size() - 2));
            if (!inner.empty()) {
                size_t p = 0;
                while (p <= inner.size()) {
                    size_t comma = inner.find(',', p);
                    std::string tok = trim(comma == std::string::npos ? inner.substr(p)
                                                                      : inner.substr(p, comma - p));
                    if (!tok.empty()) {
                        uint32_t id = 0;
                        if (!parseUint32Strict(tok, id)) return out;
                        out.unlocked[id] = 0;
                    }
                    if (comma == std::string::npos) break;
                    p = comma + 1;
                }
            }
        } else {
            return out;
        }
    }

    // Empty/comment-only TOML is valid with 0 unlocked achievements
    (void)sawAnySyntax;
    out.valid = true;
    return out;
}

} // namespace

std::string AchievementItem::displayLabel() const {
    if (unknownMetadata) {
        return "Achievement #" + std::to_string(id);
    }
    if (isSecret && !unlocked) {
        return "Secret Achievement";
    }
    return label.empty() ? ("Achievement #" + std::to_string(id)) : label;
}

std::string AchievementItem::displayDescription() const {
    if (unknownMetadata) {
        return "Unlocked ID not listed in names.toml metadata.";
    }
    if (isSecret && !unlocked) {
        return "Continue playing to unlock this secret achievement.";
    }
    if (unlocked) {
        return description.empty() ? "No description available." : description;
    }
    if (!lockedDescription.empty()) return lockedDescription;
    if (!description.empty()) return description;
    return "Locked achievement.";
}

AchievementsManager::AchievementsManager(const install::ReadOnlyFs& fs, std::string userRoot)
    : fs_(fs), userRoot_(install::normalizeRootPath(userRoot)) {}

void AchievementsManager::setUserRoot(std::string userRoot) {
    userRoot_ = install::normalizeRootPath(userRoot);
}

int64_t AchievementsManager::filetimeToUnix(int64_t filetime) {
    constexpr int64_t kTicksPerSec = 10000000LL;
    constexpr int64_t kEpochDeltaSec = 11644473600LL;
    if (filetime <= 0) return 0;
    int64_t sec = filetime / kTicksPerSec - kEpochDeltaSec;
    return sec > 0 ? sec : 0;
}

std::string AchievementsManager::formatUtcDate(int64_t unixSec) {
    if (unixSec <= 0) return {};
    std::time_t t = static_cast<std::time_t>(unixSec);
    std::tm tmBuf{};
    if (!gmtime_r(&t, &tmBuf)) return {};
    char buf[32];
    if (std::strftime(buf, sizeof buf, "%Y-%m-%d", &tmBuf) == 0) return {};
    return std::string(buf);
}

const char* AchievementsManager::stateLabel(AchievementsState st) {
    switch (st) {
    case AchievementsState::InstallNotFound: return "NOT FOUND";
    case AchievementsState::Ready: return "READY";
    case AchievementsState::MetadataMissing: return "NO METADATA";
    case AchievementsState::MetadataInvalid: return "INVALID METADATA";
    case AchievementsState::ProgressInvalid: return "INVALID PROGRESS";
    }
    return "UNKNOWN";
}

std::vector<size_t> AchievementsManager::filterIndices(const AchievementsReport& report,
                                                       FilterMode mode) {
    std::vector<size_t> idx;
    idx.reserve(report.items.size());
    for (size_t i = 0; i < report.items.size(); ++i) {
        const auto& a = report.items[i];
        if (mode == FilterMode::Unlocked && !a.unlocked) continue;
        if (mode == FilterMode::Locked && a.unlocked) continue;
        idx.push_back(i);
    }
    return idx;
}

AchievementsReport AchievementsManager::load() const {
    AchievementsReport rep{};
    auto rootSt = fs_.stat(userRoot_);
    if (userRoot_.empty() || !install::isValidRootPath(userRoot_) ||
        rootSt.error != install::FsError::Ok || !rootSt.isDir) {
        rep.state = AchievementsState::InstallNotFound;
        rep.progressUnknown = true;
        rep.detail = "GH3-NS installation user data not found.";
        return rep;
    }

    std::string achDir;
    if (!install::joinUnderRoot(userRoot_, "achievements", achDir)) {
        rep.state = AchievementsState::InstallNotFound;
        rep.progressUnknown = true;
        rep.detail = "Invalid achievements path.";
        return rep;
    }
    rep.achievementsDir = achDir;

    std::string namesFile;
    if (!install::joinUnderRoot(userRoot_, "achievements/names.toml", namesFile)) {
        rep.state = AchievementsState::InstallNotFound;
        rep.progressUnknown = true;
        return rep;
    }
    rep.namesPath = namesFile;

    // 1. Read optional names.toml (strictly read-only)
    ParsedNames parsedNames{};
    auto namesSt = fs_.stat(namesFile);
    if (namesSt.error == install::FsError::Ok && namesSt.isFile) {
        rep.metadataPresent = true;
        std::string namesText;
        if (readTextFile(fs_, namesFile, namesText) == install::FsError::Ok) {
            parsedNames = parseNamesToml(namesText);
            rep.metadataValid = parsedNames.valid;
            rep.hadDuplicateIds = parsedNames.hadDuplicates;
            if (parsedNames.valid && !parsedNames.titleId.empty()) {
                rep.titleId = parsedNames.titleId;
            }
        }
    }

    // 2. Read optional rexglue unlock progress <TitleID>.toml (strictly read-only)
    std::string progFile;
    install::joinUnderRoot(userRoot_, "achievements/" + rep.titleId + ".toml", progFile);
    rep.progressPath = progFile;

    ParsedProgress parsedProg{};
    auto progSt = progFile.empty() ? install::StatInfo{install::FsError::NotFound, false, false, false, 0}
                                   : fs_.stat(progFile);
    if (progSt.error == install::FsError::Ok && progSt.isFile) {
        rep.progressFilePresent = true;
        std::string progText;
        if (readTextFile(fs_, progFile, progText) == install::FsError::Ok) {
            parsedProg = parseProgressToml(progText);
            rep.progressValid = parsedProg.valid;
            rep.legacyProgressFormat = parsedProg.legacyFormat;
        }
        if (!rep.progressValid) {
            rep.progressUnknown = true;
        }
    } else {
        // Missing progress file when installation exists means 0 unlocks recorded yet by rexglue.
        rep.progressFilePresent = false;
        rep.progressValid = true;
    }

    // 3. Determine overall state without ever confusing unknown progress with 0 unlocked
    if (rep.metadataPresent && !rep.metadataValid) {
        rep.state = AchievementsState::MetadataInvalid;
        rep.detail = "names.toml is corrupted or unsupported.";
        if (rep.progressUnknown) {
            rep.detail += " Progress file is also invalid.";
        }
        return rep;
    }

    if (rep.progressFilePresent && !rep.progressValid) {
        rep.state = AchievementsState::ProgressInvalid;
        rep.progressUnknown = true;
        rep.detail = "Progress file (" + rep.titleId + ".toml) is invalid; progress unknown.";
        // Still expose metadata catalog if available (with unknown unlock state)
        if (rep.metadataValid) {
            rep.items = std::move(parsedNames.entries);
            rep.totalCount = static_cast<unsigned>(rep.items.size());
            for (const auto& a : rep.items) {
                rep.totalGamerscore += a.gamerscore;
                if (a.incompleteMetadata) rep.hadIncompleteMetadata = true;
            }
        }
        return rep;
    }

    if (!rep.metadataPresent) {
        rep.state = AchievementsState::MetadataMissing;
        // Older GH3-NS installation without names.toml: NOT corrupted!
        // Show unlocked IDs recorded by rexglue if any exist.
        for (const auto& kv : parsedProg.unlocked) {
            AchievementItem item{};
            item.id = kv.first;
            item.unlocked = true;
            item.unknownMetadata = true;
            item.unlockedUnix = kv.second;
            item.unlockedDate = formatUtcDate(kv.second);
            rep.items.push_back(std::move(item));
        }
        std::stable_sort(rep.items.begin(), rep.items.end(),
                         [](const AchievementItem& a, const AchievementItem& b) {
                             if (a.unlockedUnix != b.unlockedUnix)
                                 return a.unlockedUnix > b.unlockedUnix;
                             return a.id < b.id;
                         });
        rep.unlockedCount = static_cast<unsigned>(rep.items.size());
        rep.detail = rep.unlockedCount > 0
                         ? "Metadata unavailable. Launch GH3-NS once to export names.toml."
                         : "No names.toml found. Launch GH3-NS once to export metadata.";
        return rep;
    }

    // 4. Full Ready state: join names.toml metadata + rexglue unlock progress
    rep.state = AchievementsState::Ready;
    rep.items = std::move(parsedNames.entries);

    std::set<uint32_t> knownIds;
    for (auto& a : rep.items) {
        knownIds.insert(a.id);
        rep.totalGamerscore += a.gamerscore;
        if (a.incompleteMetadata) rep.hadIncompleteMetadata = true;
        auto it = parsedProg.unlocked.find(a.id);
        if (it != parsedProg.unlocked.end()) {
            a.unlocked = true;
            a.unlockedUnix = it->second;
            a.unlockedDate = formatUtcDate(it->second);
            ++rep.unlockedCount;
            rep.earnedGamerscore += a.gamerscore;
        }
    }

    // Preserve any unknown unlocked IDs from <TitleID>.toml without losing user progress
    for (const auto& kv : parsedProg.unlocked) {
        if (knownIds.find(kv.first) == knownIds.end()) {
            rep.hadUnknownUnlockIds = true;
            AchievementItem unk{};
            unk.id = kv.first;
            unk.unlocked = true;
            unk.unknownMetadata = true;
            unk.unlockedUnix = kv.second;
            unk.unlockedDate = formatUtcDate(kv.second);
            rep.items.push_back(std::move(unk));
            ++rep.unlockedCount;
        }
    }

    rep.totalCount = static_cast<unsigned>(rep.items.size());
    rep.lockedCount = rep.totalCount >= rep.unlockedCount ? (rep.totalCount - rep.unlockedCount) : 0u;
    rep.progressPercent =
        rep.totalCount > 0 ? static_cast<unsigned>((uint64_t(rep.unlockedCount) * 100u) / rep.totalCount)
                           : 0u;

    // Sort unlocked first (newest unlock first), then locked by ascending ID (matches PortZone!)
    std::stable_sort(rep.items.begin(), rep.items.end(),
                     [](const AchievementItem& a, const AchievementItem& b) {
                         if (a.unlocked != b.unlocked) return a.unlocked;
                         if (a.unlocked && a.unlockedUnix != b.unlockedUnix)
                             return a.unlockedUnix > b.unlockedUnix;
                         return a.id < b.id;
                     });

    if (rep.unlockedCount == 0) {
        rep.detail = "No achievements unlocked yet.";
    } else if (rep.unlockedCount == rep.totalCount) {
        rep.detail = "All achievements unlocked!";
    } else {
        rep.detail = "Read-only progress from rexglue (" + rep.titleId + ".toml).";
    }
    return rep;
}

} // namespace achievements
