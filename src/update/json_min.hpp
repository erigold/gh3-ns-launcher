#pragma once
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace update {

// Minimal bounds-checked JSON value & recursive-descent parser (-fno-exceptions, -fno-rtti).
struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolVal = false;
    double numVal = 0.0;
    uint64_t uintVal = 0;
    bool isUint = false;
    std::string strVal;
    std::vector<JsonValue> arrVal;
    std::vector<std::pair<std::string, JsonValue>> objVal;

    const JsonValue* find(std::string_view key) const {
        if (type != Type::Object) return nullptr;
        for (const auto& kv : objVal) {
            if (kv.first == key) return &kv.second;
        }
        return nullptr;
    }
    bool isString() const { return type == Type::String; }
    bool isBool() const { return type == Type::Bool; }
    bool isNumber() const { return type == Type::Number; }
    bool isObject() const { return type == Type::Object; }
    bool isArray() const { return type == Type::Array; }
};

class JsonParser {
public:
    static constexpr size_t kMaxBytes = 256u * 1024u;
    static constexpr int kMaxDepth = 16;

    static bool parse(std::string_view input, JsonValue& out) {
        out = {};
        if (input.empty() || input.size() > kMaxBytes) return false;
        JsonParser p(input);
        p.skipWs();
        if (!p.parseValue(out, 0)) return false;
        p.skipWs();
        return p.pos_ == p.src_.size();
    }

private:
    explicit JsonParser(std::string_view s) : src_(s) {}

    void skipWs() {
        while (pos_ < src_.size()) {
            char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool parseValue(JsonValue& out, int depth) {
        if (depth > kMaxDepth) return false;
        skipWs();
        if (pos_ >= src_.size()) return false;
        char c = src_[pos_];
        if (c == '{') return parseObject(out, depth + 1);
        if (c == '[') return parseArray(out, depth + 1);
        if (c == '"') {
            out.type = JsonValue::Type::String;
            return parseString(out.strVal);
        }
        if (c == 't') return parseLiteral("true", JsonValue::Type::Bool, true, out);
        if (c == 'f') return parseLiteral("false", JsonValue::Type::Bool, false, out);
        if (c == 'n') return parseLiteral("null", JsonValue::Type::Null, false, out);
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) return parseNumber(out);
        return false;
    }

    bool parseLiteral(std::string_view lit, JsonValue::Type t, bool bv, JsonValue& out) {
        if (src_.size() - pos_ < lit.size()) return false;
        if (src_.compare(pos_, lit.size(), lit) != 0) return false;
        pos_ += lit.size();
        out.type = t;
        out.boolVal = bv;
        return true;
    }

    static bool hexDigit(char c, uint32_t& val) {
        if (c >= '0' && c <= '9') {
            val = static_cast<uint32_t>(c - '0');
            return true;
        }
        if (c >= 'a' && c <= 'f') {
            val = 10u + static_cast<uint32_t>(c - 'a');
            return true;
        }
        if (c >= 'A' && c <= 'F') {
            val = 10u + static_cast<uint32_t>(c - 'A');
            return true;
        }
        return false;
    }

    bool parseString(std::string& out) {
        out.clear();
        if (pos_ >= src_.size() || src_[pos_] != '"') return false;
        ++pos_;
        while (pos_ < src_.size()) {
            unsigned char c = static_cast<unsigned char>(src_[pos_++]);
            if (c == '"') return true;
            if (c < 0x20u) return false;
            if (c != '\\') {
                out.push_back(static_cast<char>(c));
                continue;
            }
            if (pos_ >= src_.size()) return false;
            char esc = src_[pos_++];
            switch (esc) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                if (src_.size() - pos_ < 4) return false;
                uint32_t cp = 0;
                for (int k = 0; k < 4; ++k) {
                    uint32_t d = 0;
                    if (!hexDigit(src_[pos_++], d)) return false;
                    cp = (cp << 4) | d;
                }
                if (cp < 0x80u) {
                    out.push_back(static_cast<char>(cp));
                } else if (cp < 0x800u) {
                    out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
                    out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                } else {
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
        return false;
    }

    bool parseNumber(JsonValue& out) {
        size_t start = pos_;
        bool neg = false;
        if (src_[pos_] == '-') {
            neg = true;
            ++pos_;
        }
        if (pos_ >= src_.size()) return false;
        if (src_[pos_] == '0') {
            ++pos_;
        } else if (std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                ++pos_;
            }
        } else {
            return false;
        }
        bool isFloat = false;
        if (pos_ < src_.size() && src_[pos_] == '.') {
            isFloat = true;
            ++pos_;
            if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                return false;
            }
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                ++pos_;
            }
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            isFloat = true;
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                return false;
            }
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                ++pos_;
            }
        }
        std::string token(src_.substr(start, pos_ - start));
        char* endPtr = nullptr;
        out.type = JsonValue::Type::Number;
        out.numVal = std::strtod(token.c_str(), &endPtr);
        if (!endPtr || *endPtr != '\0') return false;
        if (!neg && !isFloat) {
            uint64_t acc = 0;
            bool overflow = false;
            for (char ch : token) {
                uint64_t d = static_cast<uint64_t>(ch - '0');
                if (acc > (UINT64_MAX - d) / 10u) {
                    overflow = true;
                    break;
                }
                acc = acc * 10u + d;
            }
            if (!overflow) {
                out.isUint = true;
                out.uintVal = acc;
            }
        }
        return true;
    }

    bool parseArray(JsonValue& out, int depth) {
        out.type = JsonValue::Type::Array;
        out.arrVal.clear();
        ++pos_; // skip '['
        skipWs();
        if (pos_ < src_.size() && src_[pos_] == ']') {
            ++pos_;
            return true;
        }
        for (;;) {
            if (out.arrVal.size() >= 1024u) return false;
            JsonValue elem;
            if (!parseValue(elem, depth)) return false;
            out.arrVal.push_back(std::move(elem));
            skipWs();
            if (pos_ >= src_.size()) return false;
            if (src_[pos_] == ']') {
                ++pos_;
                return true;
            }
            if (src_[pos_] != ',') return false;
            ++pos_;
        }
    }

    bool parseObject(JsonValue& out, int depth) {
        out.type = JsonValue::Type::Object;
        out.objVal.clear();
        ++pos_; // skip '{'
        skipWs();
        if (pos_ < src_.size() && src_[pos_] == '}') {
            ++pos_;
            return true;
        }
        for (;;) {
            if (out.objVal.size() >= 512u) return false;
            skipWs();
            std::string key;
            if (!parseString(key)) return false;
            skipWs();
            if (pos_ >= src_.size() || src_[pos_] != ':') return false;
            ++pos_;
            JsonValue val;
            if (!parseValue(val, depth)) return false;
            out.objVal.emplace_back(std::move(key), std::move(val));
            skipWs();
            if (pos_ >= src_.size()) return false;
            if (src_[pos_] == '}') {
                ++pos_;
                return true;
            }
            if (src_[pos_] != ',') return false;
            ++pos_;
        }
    }

    std::string_view src_;
    size_t pos_ = 0;
};

} // namespace update
