#pragma once
#include <cstddef>
#include <string>
#include <string_view>

namespace install {

inline constexpr size_t kMaxPathLen = 511;
inline constexpr size_t kMaxRootLen = 384;

inline bool hasUnsafeChars(std::string_view value) {
    for (unsigned char c : value) {
        if (c < 0x20u || c == 0x7fu || c == '\\') return true;
    }
    return false;
}

inline bool isValidSegment(std::string_view seg) {
    if (seg.empty() || seg == "." || seg == "..") return false;
    if (seg.back() == ' ') return false;
    for (unsigned char c : seg) {
        if (c == '/' || c == '\\' || c == ':' || c < 0x20u || c == 0x7fu) return false;
    }
    return true;
}

inline bool splitPrefix(std::string_view path, std::string_view& prefix, std::string_view& rest) {
    if (path.size() >= 6 && path.compare(0, 6, "sdmc:/") == 0) {
        prefix = path.substr(0, 6);
        rest = path.substr(6);
        return true;
    }
    if (!path.empty() && path[0] == '/') {
        prefix = path.substr(0, 1);
        rest = path.substr(1);
        return true;
    }
    return false;
}

inline bool isValidRootPath(std::string_view path) {
    if (path.empty() || path.size() > kMaxRootLen || hasUnsafeChars(path)) return false;
    std::string_view prefix, rest;
    if (!splitPrefix(path, prefix, rest)) return false;
    if (rest.empty()) return true;
    if (rest.back() == '/') rest.remove_suffix(1);
    if (rest.empty()) return false;
    size_t pos = 0;
    while (pos < rest.size()) {
        size_t slash = rest.find('/', pos);
        std::string_view seg =
            slash == std::string_view::npos ? rest.substr(pos) : rest.substr(pos, slash - pos);
        if (!isValidSegment(seg)) return false;
        if (slash == std::string_view::npos) break;
        pos = slash + 1;
    }
    return true;
}

inline std::string normalizeRootPath(std::string_view path) {
    if (!isValidRootPath(path)) return {};
    std::string out(path);
    while (out.size() > 1 && out.back() == '/' && out != "sdmc:/") {
        out.pop_back();
    }
    return out;
}

inline bool isValidRelativePath(std::string_view rel) {
    if (rel.empty() || rel.size() > 256 || hasUnsafeChars(rel)) return false;
    if (rel.front() == '/' || rel.back() == '/') return false;
    size_t pos = 0;
    while (pos < rel.size()) {
        size_t slash = rel.find('/', pos);
        std::string_view seg =
            slash == std::string_view::npos ? rel.substr(pos) : rel.substr(pos, slash - pos);
        if (!isValidSegment(seg)) return false;
        if (slash == std::string_view::npos) break;
        pos = slash + 1;
    }
    return true;
}

inline bool isContainedInRoot(std::string_view root, std::string_view candidate) {
    std::string normRoot = normalizeRootPath(root);
    if (normRoot.empty() || candidate.empty() || candidate.size() > kMaxPathLen ||
        hasUnsafeChars(candidate)) {
        return false;
    }
    std::string_view cp, crest;
    if (!splitPrefix(candidate, cp, crest)) return false;
    std::string normCand(candidate);
    while (normCand.size() > 1 && normCand.back() == '/' && normCand != "sdmc:/") {
        normCand.pop_back();
    }
    if (normCand == normRoot) return true;
    if (normRoot == "/" || normRoot == "sdmc:/") {
        if (normCand.size() <= normRoot.size() ||
            normCand.compare(0, normRoot.size(), normRoot) != 0) {
            return false;
        }
        return isValidRelativePath(std::string_view(normCand).substr(normRoot.size()));
    }
    if (normCand.size() <= normRoot.size() + 1) return false;
    if (normCand.compare(0, normRoot.size(), normRoot) != 0) return false;
    if (normCand[normRoot.size()] != '/') return false;
    return isValidRelativePath(std::string_view(normCand).substr(normRoot.size() + 1));
}

inline bool joinUnderRoot(std::string_view root, std::string_view rel, std::string& out) {
    std::string normRoot = normalizeRootPath(root);
    if (normRoot.empty() || !isValidRelativePath(rel)) return false;
    std::string joined =
        (normRoot == "/" || normRoot == "sdmc:/") ? (normRoot + std::string(rel))
                                                  : (normRoot + "/" + std::string(rel));
    if (joined.size() > kMaxPathLen || !isContainedInRoot(normRoot, joined)) return false;
    out = std::move(joined);
    return true;
}

inline bool isSafeExecutablePath(std::string_view path) {
    if (path.empty() || path.size() > kMaxPathLen || hasUnsafeChars(path)) return false;
    for (unsigned char c : path) {
        if (c == ' ' || c == '\t') return false;
    }
    std::string_view prefix, rest;
    if (!splitPrefix(path, prefix, rest) || rest.empty()) return false;
    if (!isValidRelativePath(rest)) return false;
    return path.size() > 4 && path.compare(path.size() - 4, 4, ".nro") == 0;
}

} // namespace install
