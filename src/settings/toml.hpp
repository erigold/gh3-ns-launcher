#pragma once
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace settings {

enum class TomlType { Bool, Int, Float, String, Array, InlineTable };

struct TomlValue {
    TomlType type = TomlType::String;
    bool boolVal = false;
    int64_t intVal = 0;
    double floatVal = 0.0;
    std::string rawVal;
    std::string strVal;

    bool operator==(const TomlValue& o) const {
        if (type != o.type) return false;
        switch (type) {
        case TomlType::Bool: return boolVal == o.boolVal;
        case TomlType::Int: return intVal == o.intVal;
        case TomlType::Float: return rawVal == o.rawVal;
        case TomlType::String: return strVal == o.strVal;
        case TomlType::Array:
        case TomlType::InlineTable: return rawVal == o.rawVal;
        }
        return false;
    }
    bool operator!=(const TomlValue& o) const { return !(*this == o); }
};

struct TomlEntry {
    std::string table; // "" for root table
    std::string key;
    TomlValue value;
    size_t lineStart = 0;
    size_t lineEnd = 0; // excludes \r\n or \n
    size_t valStart = 0;
    size_t valEnd = 0;
};

struct CommentedRootKey {
    std::string key;
    size_t lineStart = 0;
    size_t lineEnd = 0;
};

struct TomlDocument {
    bool valid = false;
    std::string error;
    size_t errorLine = 0;
    bool usesCrlf = false;
    size_t firstTableOffset = std::string::npos;
    std::vector<TomlEntry> entries;
    std::vector<CommentedRootKey> commentedRootKeys;

    const TomlEntry* findRoot(std::string_view key) const {
        for (const auto& e : entries) {
            if (e.table.empty() && e.key == key) return &e;
        }
        return nullptr;
    }

    const CommentedRootKey* findCommentedRoot(std::string_view key) const {
        for (const auto& c : commentedRootKeys) {
            if (c.key == key) return &c;
        }
        return nullptr;
    }
};

namespace detail {

inline bool isBareKeyChar(unsigned char c) {
    return std::isalnum(c) || c == '_' || c == '-';
}

inline size_t skipWs(std::string_view s, size_t i) {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    return i;
}

inline bool parseQuotedString(std::string_view line,
                              size_t start,
                              size_t& endOut,
                              std::string& decodedOut) {
    if (start >= line.size()) return false;
    char q = line[start];
    if (q != '"' && q != '\'') return false;
    // Reject multiline triple-quoted strings in root config validation for strictness
    if (start + 2 < line.size() && line[start + 1] == q && line[start + 2] == q) return false;
    decodedOut.clear();
    size_t i = start + 1;
    while (i < line.size()) {
        char c = line[i];
        if (q == '"' && c == '\\') {
            if (i + 1 >= line.size()) return false;
            char esc = line[++i];
            switch (esc) {
            case '"': decodedOut.push_back('"'); break;
            case '\\': decodedOut.push_back('\\'); break;
            case 'n': decodedOut.push_back('\n'); break;
            case 'r': decodedOut.push_back('\r'); break;
            case 't': decodedOut.push_back('\t'); break;
            case 'b': decodedOut.push_back('\b'); break;
            case 'f': decodedOut.push_back('\f'); break;
            default: return false;
            }
            ++i;
            continue;
        }
        if (c == q) {
            endOut = i + 1;
            return true;
        }
        if (static_cast<unsigned char>(c) < 0x20u && c != '\t') return false;
        decodedOut.push_back(c);
        ++i;
    }
    return false;
}

inline bool parseBalanced(std::string_view line, size_t start, char openC, char closeC, size_t& endOut) {
    int depth = 0;
    size_t i = start;
    while (i < line.size()) {
        char c = line[i];
        if (c == '"' || c == '\'') {
            std::string dummy;
            size_t strEnd = 0;
            if (!parseQuotedString(line, i, strEnd, dummy)) return false;
            i = strEnd;
            continue;
        }
        if (c == openC) ++depth;
        else if (c == closeC) {
            --depth;
            if (depth == 0) {
                endOut = i + 1;
                return true;
            }
        }
        ++i;
    }
    return false;
}

inline bool parseValueToken(std::string_view line,
                            size_t start,
                            size_t& endOut,
                            TomlValue& valOut) {
    if (start >= line.size()) return false;
    char c = line[start];
    if (c == '"' || c == '\'') {
        std::string decoded;
        if (!parseQuotedString(line, start, endOut, decoded)) return false;
        valOut.type = TomlType::String;
        valOut.strVal = std::move(decoded);
        valOut.rawVal = std::string(line.substr(start, endOut - start));
        return true;
    }
    if (c == '[') {
        if (!parseBalanced(line, start, '[', ']', endOut)) return false;
        valOut.type = TomlType::Array;
        valOut.rawVal = std::string(line.substr(start, endOut - start));
        return true;
    }
    if (c == '{') {
        if (!parseBalanced(line, start, '{', '}', endOut)) return false;
        valOut.type = TomlType::InlineTable;
        valOut.rawVal = std::string(line.substr(start, endOut - start));
        return true;
    }
    // Unquoted scalar up to whitespace or '#'
    size_t i = start;
    while (i < line.size() && line[i] != ' ' && line[i] != '\t' && line[i] != '#') ++i;
    endOut = i;
    std::string_view tok = line.substr(start, endOut - start);
    if (tok.empty()) return false;
    if (tok == "true" || tok == "false") {
        valOut.type = TomlType::Bool;
        valOut.boolVal = (tok == "true");
        valOut.rawVal = std::string(tok);
        return true;
    }
    // Parse integer or float (supporting optional sign and underscores)
    std::string cleaned;
    cleaned.reserve(tok.size());
    bool hasDotOrExp = false;
    bool prevDigit = false;
    for (size_t k = 0; k < tok.size(); ++k) {
        char ch = tok[k];
        if (ch == '_') {
            if (!prevDigit || k + 1 >= tok.size() || !std::isdigit(static_cast<unsigned char>(tok[k + 1])))
                return false;
            prevDigit = false;
            continue;
        }
        if (ch == '.' || ch == 'e' || ch == 'E') hasDotOrExp = true;
        prevDigit = std::isdigit(static_cast<unsigned char>(ch)) != 0;
        cleaned.push_back(ch);
    }
    if (cleaned.empty()) return false;
    char* endPtr = nullptr;
    if (!hasDotOrExp) {
        // Require sign + digits only
        size_t pos = (cleaned[0] == '+' || cleaned[0] == '-') ? 1u : 0u;
        if (pos >= cleaned.size()) return false;
        for (size_t k = pos; k < cleaned.size(); ++k) {
            if (!std::isdigit(static_cast<unsigned char>(cleaned[k]))) return false;
        }
        long long v = std::strtoll(cleaned.c_str(), &endPtr, 10);
        if (!endPtr || *endPtr != '\0') return false;
        valOut.type = TomlType::Int;
        valOut.intVal = static_cast<int64_t>(v);
        valOut.rawVal = std::string(tok);
        return true;
    }
    double dv = std::strtod(cleaned.c_str(), &endPtr);
    if (!endPtr || *endPtr != '\0') return false;
    valOut.type = TomlType::Float;
    valOut.floatVal = dv;
    valOut.rawVal = std::string(tok);
    return true;
}

inline void tryRecordCommentedRootKey(std::string_view line,
                                      size_t lineStart,
                                      size_t lineEnd,
                                      TomlDocument& doc) {
    size_t i = skipWs(line, 0);
    if (i >= line.size() || line[i] != '#') return;
    i = skipWs(line, i + 1);
    size_t keyStart = i;
    while (i < line.size() && isBareKeyChar(static_cast<unsigned char>(line[i]))) ++i;
    if (i == keyStart) return;
    std::string_view key = line.substr(keyStart, i - keyStart);
    i = skipWs(line, i);
    if (i >= line.size() || line[i] != '=') return;
    i = skipWs(line, i + 1);
    TomlValue dummy;
    size_t valEnd = 0;
    if (!parseValueToken(line, i, valEnd, dummy)) return;
    size_t trail = skipWs(line, valEnd);
    if (trail < line.size() && line[trail] != '#') return;
    doc.commentedRootKeys.push_back({std::string(key), lineStart, lineEnd});
}

} // namespace detail

inline TomlDocument parseToml(std::string_view text) {
    TomlDocument doc;
    // Reject embedded NUL or invalid UTF-8 BOM/control characters
    for (size_t i = 0; i < text.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(text[i]);
        if (c == 0u || (c < 0x20u && c != '\n' && c != '\r' && c != '\t')) {
            doc.error = "Invalid control byte in TOML";
            doc.errorLine = 1;
            return doc;
        }
    }

    std::string currentTable;
    std::map<std::pair<std::string, std::string>, bool> seenKeys;
    size_t pos = 0;
    size_t lineNo = 0;

    while (pos <= text.size()) {
        if (pos == text.size()) break;
        ++lineNo;
        size_t lineStart = pos;
        size_t nl = text.find('\n', pos);
        size_t rawEnd = (nl == std::string_view::npos) ? text.size() : nl;
        size_t lineEnd = rawEnd;
        if (lineEnd > lineStart && text[lineEnd - 1] == '\r') {
            doc.usesCrlf = true;
            --lineEnd;
        }
        pos = (nl == std::string_view::npos) ? text.size() : (nl + 1);

        std::string_view line = text.substr(lineStart, lineEnd - lineStart);
        size_t i = detail::skipWs(line, 0);
        if (i >= line.size()) continue;
        if (line[i] == '#') {
            if (currentTable.empty()) {
                detail::tryRecordCommentedRootKey(line, lineStart, lineEnd, doc);
            }
            continue;
        }

        // Table header [name] or [[name]]
        if (line[i] == '[') {
            bool isArray = (i + 1 < line.size() && line[i + 1] == '[');
            size_t start = i + (isArray ? 2u : 1u);
            size_t close = line.find(isArray ? "]]" : "]", start);
            if (close == std::string_view::npos) {
                doc.error = "Unclosed TOML table header";
                doc.errorLine = lineNo;
                return doc;
            }
            std::string_view tbl = line.substr(start, close - start);
            size_t tStart = detail::skipWs(tbl, 0);
            size_t tEnd = tbl.size();
            while (tEnd > tStart && (tbl[tEnd - 1] == ' ' || tbl[tEnd - 1] == '\t')) --tEnd;
            tbl = tbl.substr(tStart, tEnd - tStart);
            if (tbl.empty()) {
                doc.error = "Empty TOML table header";
                doc.errorLine = lineNo;
                return doc;
            }
            size_t after = detail::skipWs(line, close + (isArray ? 2u : 1u));
            if (after < line.size() && line[after] != '#') {
                doc.error = "Trailing content after TOML table header";
                doc.errorLine = lineNo;
                return doc;
            }
            if (doc.firstTableOffset == std::string::npos) {
                doc.firstTableOffset = lineStart;
            }
            currentTable = std::string(tbl);
            continue;
        }

        // Key = value
        std::string key;
        if (line[i] == '"' || line[i] == '\'') {
            size_t keyEnd = 0;
            if (!detail::parseQuotedString(line, i, keyEnd, key) || key.empty()) {
                doc.error = "Invalid quoted TOML key";
                doc.errorLine = lineNo;
                return doc;
            }
            i = keyEnd;
        } else {
            size_t keyStart = i;
            while (i < line.size() && detail::isBareKeyChar(static_cast<unsigned char>(line[i]))) ++i;
            if (i == keyStart) {
                doc.error = "Invalid TOML key";
                doc.errorLine = lineNo;
                return doc;
            }
            key = std::string(line.substr(keyStart, i - keyStart));
        }

        i = detail::skipWs(line, i);
        if (i >= line.size() || line[i] != '=') {
            doc.error = "Missing '=' in TOML assignment";
            doc.errorLine = lineNo;
            return doc;
        }
        i = detail::skipWs(line, i + 1);
        TomlValue val;
        size_t valEndRel = 0;
        if (!detail::parseValueToken(line, i, valEndRel, val)) {
            doc.error = "Invalid TOML value";
            doc.errorLine = lineNo;
            return doc;
        }
        size_t after = detail::skipWs(line, valEndRel);
        if (after < line.size() && line[after] != '#') {
            doc.error = "Unexpected trailing tokens in TOML line";
            doc.errorLine = lineNo;
            return doc;
        }
        auto mapKey = std::make_pair(currentTable, key);
        if (seenKeys.count(mapKey)) {
            doc.error = "Duplicate TOML key: " + key;
            doc.errorLine = lineNo;
            return doc;
        }
        seenKeys[mapKey] = true;

        TomlEntry ent;
        ent.table = currentTable;
        ent.key = std::move(key);
        ent.value = std::move(val);
        ent.lineStart = lineStart;
        ent.lineEnd = lineEnd;
        ent.valStart = lineStart + i;
        ent.valEnd = lineStart + valEndRel;
        doc.entries.push_back(std::move(ent));
    }

    doc.valid = true;
    return doc;
}

struct RootPatch {
    std::string key;
    std::string rawValue; // e.g. "true" or "false"
};

// Apply surgical span edits to root-level keys, preserving all comments, formatting,
// line endings, unknown keys and tables. Re-parses and verifies semantic equivalence
// of every untouched key before returning true.
inline bool patchRootToml(std::string_view original,
                          const std::vector<RootPatch>& patches,
                          std::string& outText,
                          std::string& outError) {
    auto doc = parseToml(original);
    if (!doc.valid) {
        outError = doc.error;
        return false;
    }

    struct SpanEdit {
        size_t start;
        size_t end;
        std::string replacement;
    };
    std::vector<SpanEdit> edits;
    std::vector<RootPatch> toInsert;

    for (const auto& p : patches) {
        if (const auto* existing = doc.findRoot(p.key)) {
            edits.push_back({existing->valStart, existing->valEnd, p.rawValue});
        } else if (const auto* commented = doc.findCommentedRoot(p.key)) {
            edits.push_back({commented->lineStart, commented->lineEnd, p.key + " = " + p.rawValue});
        } else {
            toInsert.push_back(p);
        }
    }

    // Apply in-place edits from back to front so earlier offsets stay valid.
    std::string result(original);
    for (size_t i = 0; i < edits.size(); ++i) {
        for (size_t j = i + 1; j < edits.size(); ++j) {
            if (edits[j].start > edits[i].start) std::swap(edits[i], edits[j]);
        }
    }
    for (const auto& e : edits) {
        result.replace(e.start, e.end - e.start, e.replacement);
    }

    if (!toInsert.empty()) {
        const std::string nl = doc.usesCrlf ? "\r\n" : "\n";
        auto reparsed = parseToml(result);
        if (!reparsed.valid) {
            outError = "Internal reparse failed before insertion";
            return false;
        }
        std::string block;
        for (const auto& p : toInsert) {
            block += p.key + " = " + p.rawValue + nl;
        }
        if (reparsed.firstTableOffset != std::string::npos) {
            result.insert(reparsed.firstTableOffset, block + nl);
        } else {
            if (!result.empty() && result.back() != '\n') result += nl;
            result += block;
        }
    }

    // Post-edit semantic verification: re-parse and verify all untouched keys match exactly.
    auto verified = parseToml(result);
    if (!verified.valid) {
        outError = "Post-edit TOML verification failed: " + verified.error;
        return false;
    }
    std::map<std::string, std::string> patchedMap;
    for (const auto& p : patches) patchedMap[p.key] = p.rawValue;

    for (const auto& oldEnt : doc.entries) {
        if (oldEnt.table.empty() && patchedMap.count(oldEnt.key)) continue;
        bool matched = false;
        for (const auto& newEnt : verified.entries) {
            if (newEnt.table == oldEnt.table && newEnt.key == oldEnt.key) {
                if (newEnt.value != oldEnt.value) {
                    outError = "Unrelated key changed during patch: " + oldEnt.key;
                    return false;
                }
                matched = true;
                break;
            }
        }
        if (!matched) {
            outError = "Unrelated key lost during patch: " + oldEnt.key;
            return false;
        }
    }
    for (const auto& p : patches) {
        const auto* ent = verified.findRoot(p.key);
        if (!ent || ent->value.rawVal != p.rawValue) {
            outError = "Patched key verification mismatch: " + p.key;
            return false;
        }
    }

    outText = std::move(result);
    return true;
}

} // namespace settings
