// © 2025 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
#pragma once

#include "OldText.h"

#include <cassert>
#include <cctype>
#include <clocale>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <locale>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace Aestra {

namespace json_detail {

/// The active C locale's decimal separator (".", ",", …).
///
/// Read fresh every time: the process locale can change at runtime, and in a
/// plugin host it changes without our involvement.
inline const char* localeDecimalPoint() {
    const std::lconv* conv = std::localeconv();
    if (conv == nullptr || conv->decimal_point == nullptr || *conv->decimal_point == '\0') {
        return ".";
    }
    return conv->decimal_point;
}

/// Rewrite the locale's decimal separator to '.', in place.
///
/// JSON has exactly one decimal separator and it is '.', regardless of what the
/// process locale thinks. A free function in json_detail rather than a member:
/// it holds no JSON state, and the regression test needs to drive it against a
/// separator this machine's locales may not offer — without that widening
/// JSON's own public surface.
inline void normalizeDecimalPointToDot(char* buf, size_t bufSize, const char* decimalPoint) {
    // The rewrite only ever shrinks the string, so it cannot overflow today.
    // Asserted anyway so a future edit cannot turn bufSize into a promise this
    // function silently stopped keeping.
    assert(buf != nullptr && std::strlen(buf) < bufSize);
    (void)bufSize;

    if (decimalPoint == nullptr || std::strcmp(decimalPoint, ".") == 0) {
        return;
    }
    char* found = std::strstr(buf, decimalPoint);
    if (found == nullptr) {
        return; // Integral value: printf emitted no separator at all.
    }
    const size_t sepLen = std::strlen(decimalPoint);
    *found = '.';
    if (sepLen > 1) {
        // Multi-byte separator: close the gap left behind. POSIX permits this
        // even though the common locales are single-byte.
        const size_t tailLen = std::strlen(found + sepLen);
        std::memmove(found + 1, found + sepLen, tailLen + 1);
    }
}

} // namespace json_detail

// =============================================================================
// Lightweight JSON Parser
// =============================================================================
class JSON {
public:
    enum class Type { Null, Boolean, Number, String, Array, Object };

    JSON() : type_(Type::Null) {}
    JSON(bool value) : type_(Type::Boolean), boolValue_(value) {}
    JSON(double value) : type_(Type::Number), numberValue_(value) {}
    JSON(const std::string& value) : type_(Type::String), stringValue_(value) {}
    JSON(const char* value) : type_(Type::String), stringValue_(value) {}

    // Type checking
    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isBool() const { return type_ == Type::Boolean; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isString() const { return type_ == Type::String; }
    bool isArray() const { return type_ == Type::Array; }
    bool isObject() const { return type_ == Type::Object; }

    // Value getters
    bool asBool() const { return boolValue_; }
    double asNumber() const { return numberValue_; }
    // Checked integer reads: converting a non-finite or out-of-range double to an integer is undefined
    // behaviour, and parseNumber hands back infinity for a literal the document cannot represent. These
    // return 0 for anything that is not a finite, in-range integer value, so a hostile or damaged file
    // defaults instead of invoking UB at every cast site.
    int asInt() const {
        if (!std::isfinite(numberValue_) || numberValue_ > static_cast<double>(std::numeric_limits<int>::max()) ||
            numberValue_ < static_cast<double>(std::numeric_limits<int>::lowest())) {
            return 0;
        }
        return static_cast<int>(numberValue_);
    }
    uint64_t asUint64() const {
        if (!std::isfinite(numberValue_) || numberValue_ < 0.0 || numberValue_ >= 18446744073709551616.0) {
            return 0;
        }
        return static_cast<uint64_t>(numberValue_);
    }
    uint32_t asUint32() const {
        if (!std::isfinite(numberValue_) || numberValue_ < 0.0 || numberValue_ > 4294967295.0) {
            return 0;
        }
        return static_cast<uint32_t>(numberValue_);
    }
    const std::string& asString() const { return stringValue_; }

    // [SEC-RTM-014] Return by value to avoid exposing a mutable global static.
    // Callers who modify the returned value on a non-array/non-object JSON
    // get their own copy that disappears at scope end — no cross-call contamination.
    std::vector<JSON> asArray() {
        if (type_ != Type::Array) {
            return {};
        }
        return *arrayValue_;
    }
    // The const overloads return the real contents by const reference. They
    // used to return an always-empty static (a regression in #179), so any read
    // through a const JSON silently saw no elements and callers had to dodge it
    // by binding non-const. Read-only access to the real data exposes nothing
    // mutable, which is the concern SEC-RTM-014 is about.
    const std::vector<JSON>& asArray() const {
        static const std::vector<JSON> e;
        return (type_ == Type::Array && arrayValue_) ? *arrayValue_ : e;
    }
    std::map<std::string, JSON> asObject() {
        if (type_ != Type::Object) {
            return {};
        }
        return *objectValue_;
    }
    const std::map<std::string, JSON>& asObject() const {
        static const std::map<std::string, JSON> e;
        return (type_ == Type::Object && objectValue_) ? *objectValue_ : e;
    }

    // Array operations
    static JSON array() {
        JSON json;
        json.type_ = Type::Array;
        json.arrayValue_ = std::make_shared<std::vector<JSON>>();
        return json;
    }

    void push(const JSON& value) {
        if (type_ != Type::Array)
            return;
        arrayValue_->push_back(value);
    }

    size_t size() const {
        if (type_ == Type::Array)
            return arrayValue_->size();
        if (type_ == Type::Object)
            return objectValue_->size();
        return 0;
    }

    JSON& operator[](size_t index) {
        if (type_ != Type::Array || index >= arrayValue_->size()) {
            static JSON null;
            return null;
        }
        return (*arrayValue_)[index];
    }

    const JSON& operator[](size_t index) const {
        if (type_ != Type::Array || index >= arrayValue_->size()) {
            static JSON null;
            return null;
        }
        return (*arrayValue_)[index];
    }

    // Object operations
    static JSON object() {
        JSON json;
        json.type_ = Type::Object;
        json.objectValue_ = std::make_shared<std::map<std::string, JSON>>();
        return json;
    }

    void set(const std::string& key, const JSON& value) {
        if (type_ != Type::Object)
            return;
        (*objectValue_)[key] = value;
    }

    JSON& operator[](const std::string& key) {
        if (type_ != Type::Object) {
            static JSON null;
            return null;
        }
        return (*objectValue_)[key];
    }

    const JSON& operator[](const std::string& key) const {
        if (type_ != Type::Object) {
            static JSON null;
            return null;
        }
        auto it = objectValue_->find(key);
        if (it == objectValue_->end()) {
            static JSON null;
            return null;
        }
        return it->second;
    }

    bool has(const std::string& key) const {
        if (type_ != Type::Object)
            return false;
        return objectValue_->find(key) != objectValue_->end();
    }

    // Serialization
    std::string toString(int indent = 0) const {
        std::stringstream ss;
        serialize(ss, indent, 0);
        return ss.str();
    }

    /// @p s as a quoted, escaped JSON string literal. For hand-built JSON text (logs) that must not let
    /// a caller-controlled string break out of its string context.
    static std::string quoted(const std::string& s) { return "\"" + escapeString(s) + "\""; }
    /// @p s escaped for the inside of a JSON string literal, without the quotes: for text spliced into
    /// a string that is already open. Same escaping as quoted().
    static std::string escaped(const std::string& s) { return escapeString(s); }

    // Parsing
    static JSON parse(const std::string& jsonString) {
        if (exceedsMaxDepth(jsonString)) {
            return JSON();
        }
        size_t pos = 0;
        return parseValue(jsonString, pos, 0);
    }

    // Parse one complete JSON document, rejecting malformed syntax and any
    // non-whitespace suffix. Keep parse() for compatibility with non-file call
    // sites that historically accepted a prefix value.
    static JSON parseStrict(const std::string& jsonString, bool& consumedAllInput) {
        consumedAllInput = false;
        if (exceedsMaxDepth(jsonString) || !isStrictJsonDocument(jsonString)) {
            return JSON();
        }
        size_t pos = 0;
        JSON value = parseValue(jsonString, pos, 0);
        skipWhitespace(jsonString, pos);
        consumedAllInput = pos == jsonString.size();
        return value;
    }

private:
    Type type_;
    bool boolValue_ = false;
    double numberValue_ = 0.0;
    std::string stringValue_;
    std::shared_ptr<std::vector<JSON>> arrayValue_;
    std::shared_ptr<std::map<std::string, JSON>> objectValue_;

    static std::string escapeString(const std::string& in) {
        std::string out;
        out.reserve(in.size());
        for (char ch : in) {
            switch (ch) {
            case '\\':
                out += "\\\\";
                break;
            case '"':
                out += "\\\"";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            case '\b':
                out += "\\b";
                break;
            case '\f':
                out += "\\f";
                break;
            default:
                // Every other C0 control character is unrepresentable raw: RFC 8259 allows no unescaped
                // byte below 0x20, and parseStrictString rejects one. Writing it raw produced a project
                // that this reader refuses to load — saved by the app, unreadable by the app.
                if (static_cast<unsigned char>(ch) < 0x20) {
                    static const char* kHex = "0123456789abcdef";
                    const unsigned char byte = static_cast<unsigned char>(ch);
                    out += "\\u00";
                    out += kHex[(byte >> 4) & 0x0F];
                    out += kHex[byte & 0x0F];
                } else {
                    out += ch;
                }
                break;
            }
        }
        return out;
    }

    // Round-trip-precise, exponent-free decimal formatting for doubles.
    // Plain stream insertion defaults to 6 significant digits, which silently
    // truncated every double in saved projects (a clip at beat 1024.125 came
    // back as 1024.12 — an audible position shift). Tries the fewest
    // significant digits in [15..17] whose plain-decimal rendering strtod's
    // back to the identical bits, then trims trailing zeros. Plain decimal
    // (never exponent form) keeps output readable and parseable by every
    // existing consumer.
    //
    // Locale: snprintf("%f") and strtod both honour LC_NUMERIC, so under a
    // comma-decimal locale this used to emit `1,5` — not merely ugly, but
    // invalid JSON that no longer reloads. The exactness check is deliberately
    // performed *before* normalisation, so printf and strtod stay in agreement
    // with each other whatever the locale is; only the emitted text is forced
    // to JSON's '.'. Aestra hosts third-party plugin binaries, and a plugin
    // calling setlocale(LC_ALL, "") is a documented DAW hazard, so this cannot
    // be dismissed as a configuration the user is responsible for avoiding.
    static void formatNumber(char* buf, size_t bufSize, double v) {
        if (!std::isfinite(v)) {
            // Preserve prior stream behavior for non-finite values ("nan"/"inf");
            // they are invalid JSON either way and callers guard against them.
            std::snprintf(buf, bufSize, "%g", v);
            return;
        }
        const double magnitude = std::fabs(v);
        const int exp10 = (magnitude > 0.0) ? static_cast<int>(std::floor(std::log10(magnitude))) : 0;
        bool exact = false;
        for (int sigDigits = 15; sigDigits <= 17 && !exact; ++sigDigits) {
            // log10 can be off by one near powers of ten; bump decimals to recover.
            for (int bump = 0; bump <= 2 && !exact; ++bump) {
                int decimals = sigDigits - 1 - exp10 + bump;
                decimals = decimals < 0 ? 0 : (decimals > 340 ? 340 : decimals);
                std::snprintf(buf, bufSize, "%.*f", decimals, v);
                // Same locale on both sides, so this comparison stays honest.
                exact = (std::strtod(buf, nullptr) == v);
            }
        }
        // Only now force JSON's separator; the trailing-zero trim below and
        // every consumer of this buffer expect '.'.
        json_detail::normalizeDecimalPointToDot(buf, bufSize, json_detail::localeDecimalPoint());
        char* dot = std::strchr(buf, '.');
        if (dot != nullptr) {
            char* end = buf + std::strlen(buf);
            while (end > buf && *(end - 1) == '0') {
                --end;
            }
            if (end > buf && *(end - 1) == '.') {
                --end;
            }
            *end = '\0';
        }
    }

    void serialize(std::stringstream& ss, int indent, int depth) const {
        std::string indentStr(depth * indent, ' ');
        std::string nextIndentStr((depth + 1) * indent, ' ');

        switch (type_) {
        case Type::Null:
            ss << "null";
            break;
        case Type::Boolean:
            ss << (boolValue_ ? "true" : "false");
            break;
        case Type::Number: {
            char numBuf[512];
            formatNumber(numBuf, sizeof(numBuf), numberValue_);
            ss << numBuf;
            break;
        }
        case Type::String:
            ss << "\"" << escapeString(stringValue_) << "\"";
            break;
        case Type::Array:
            ss << "[";
            if (indent > 0 && !arrayValue_->empty())
                ss << "\n";
            for (size_t i = 0; i < arrayValue_->size(); ++i) {
                if (indent > 0)
                    ss << nextIndentStr;
                (*arrayValue_)[i].serialize(ss, indent, depth + 1);
                if (i < arrayValue_->size() - 1)
                    ss << ",";
                if (indent > 0)
                    ss << "\n";
            }
            if (indent > 0 && !arrayValue_->empty())
                ss << indentStr;
            ss << "]";
            break;
        case Type::Object:
            ss << "{";
            if (indent > 0 && !objectValue_->empty())
                ss << "\n";
            size_t count = 0;
            for (const auto& pair : *objectValue_) {
                if (indent > 0)
                    ss << nextIndentStr;
                ss << "\"" << escapeString(pair.first) << "\":";
                if (indent > 0)
                    ss << " ";
                pair.second.serialize(ss, indent, depth + 1);
                if (count < objectValue_->size() - 1)
                    ss << ",";
                if (indent > 0)
                    ss << "\n";
                count++;
            }
            if (indent > 0 && !objectValue_->empty())
                ss << indentStr;
            ss << "}";
            break;
        }
    }

    static void skipWhitespace(const std::string& str, size_t& pos) {
        while (pos < str.size() && std::isspace(static_cast<unsigned char>(str[pos]))) {
            pos++;
        }
    }

    static constexpr size_t kMaxJsonDepth = 1024; // Prevent stack exhaustion on crafted input

    static bool exceedsMaxDepth(const std::string& str) {
        size_t depth = 0;
        bool inString = false;
        bool escaped = false;

        for (char c : str) {
            if (inString) {
                if (escaped) {
                    escaped = false;
                } else if (c == '\\') {
                    escaped = true;
                } else if (c == '"') {
                    inString = false;
                }
                continue;
            }

            if (c == '"') {
                inString = true;
            } else if (c == '{' || c == '[') {
                if (++depth > kMaxJsonDepth) {
                    return true;
                }
            } else if ((c == '}' || c == ']') && depth > 0) {
                --depth;
            }
        }
        return false;
    }

    static bool isJsonWhitespace(char ch) { return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r'; }

    static void skipJsonWhitespace(const std::string& str, size_t& pos) {
        while (pos < str.size() && isJsonWhitespace(str[pos])) {
            ++pos;
        }
    }

    static bool isJsonDigit(char ch) { return ch >= '0' && ch <= '9'; }

    static bool isJsonHexDigit(char ch) {
        return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
    }

    static bool parseStrictString(const std::string& str, size_t& pos) {
        if (pos >= str.size() || str[pos] != '"') {
            return false;
        }
        ++pos;

        while (pos < str.size()) {
            const unsigned char ch = static_cast<unsigned char>(str[pos++]);
            if (ch == '"') {
                return true;
            }
            if (ch < 0x20) {
                return false;
            }
            if (ch != '\\') {
                continue;
            }
            if (pos >= str.size()) {
                return false;
            }

            const char escape = str[pos++];
            switch (escape) {
            case '"':
            case '\\':
            case '/':
            case 'b':
            case 'f':
            case 'n':
            case 'r':
            case 't':
                break;
            case 'u':
                if (str.size() - pos < 4) {
                    return false;
                }
                for (size_t digit = 0; digit < 4; ++digit) {
                    if (!isJsonHexDigit(str[pos + digit])) {
                        return false;
                    }
                }
                pos += 4;
                break;
            default:
                return false;
            }
        }
        return false;
    }

    static bool parseStrictNumber(const std::string& str, size_t& pos) {
        if (pos < str.size() && str[pos] == '-') {
            ++pos;
        }
        if (pos >= str.size()) {
            return false;
        }

        if (str[pos] == '0') {
            ++pos;
            if (pos < str.size() && isJsonDigit(str[pos])) {
                return false;
            }
        } else if (str[pos] >= '1' && str[pos] <= '9') {
            do {
                ++pos;
            } while (pos < str.size() && isJsonDigit(str[pos]));
        } else {
            return false;
        }

        if (pos < str.size() && str[pos] == '.') {
            ++pos;
            if (pos >= str.size() || !isJsonDigit(str[pos])) {
                return false;
            }
            do {
                ++pos;
            } while (pos < str.size() && isJsonDigit(str[pos]));
        }

        if (pos < str.size() && (str[pos] == 'e' || str[pos] == 'E')) {
            ++pos;
            if (pos < str.size() && (str[pos] == '+' || str[pos] == '-')) {
                ++pos;
            }
            if (pos >= str.size() || !isJsonDigit(str[pos])) {
                return false;
            }
            do {
                ++pos;
            } while (pos < str.size() && isJsonDigit(str[pos]));
        }
        return true;
    }

    static bool parseStrictValue(const std::string& str, size_t& pos, size_t depth) {
        if (depth > kMaxJsonDepth) {
            return false;
        }
        skipJsonWhitespace(str, pos);
        if (pos >= str.size()) {
            return false;
        }

        const char ch = str[pos];
        if (ch == '"') {
            return parseStrictString(str, pos);
        }
        if (ch == '-' || isJsonDigit(ch)) {
            return parseStrictNumber(str, pos);
        }
        if (str.compare(pos, 4, "true") == 0) {
            pos += 4;
            return true;
        }
        if (str.compare(pos, 5, "false") == 0) {
            pos += 5;
            return true;
        }
        if (str.compare(pos, 4, "null") == 0) {
            pos += 4;
            return true;
        }

        if (ch == '[') {
            ++pos;
            skipJsonWhitespace(str, pos);
            if (pos < str.size() && str[pos] == ']') {
                ++pos;
                return true;
            }
            while (true) {
                if (!parseStrictValue(str, pos, depth + 1)) {
                    return false;
                }
                skipJsonWhitespace(str, pos);
                if (pos >= str.size()) {
                    return false;
                }
                const char delimiter = str[pos++];
                if (delimiter == ']') {
                    return true;
                }
                if (delimiter != ',') {
                    return false;
                }
            }
        }

        if (ch == '{') {
            ++pos;
            skipJsonWhitespace(str, pos);
            if (pos < str.size() && str[pos] == '}') {
                ++pos;
                return true;
            }
            while (true) {
                if (!parseStrictString(str, pos)) {
                    return false;
                }
                skipJsonWhitespace(str, pos);
                if (pos >= str.size() || str[pos++] != ':') {
                    return false;
                }
                if (!parseStrictValue(str, pos, depth + 1)) {
                    return false;
                }
                skipJsonWhitespace(str, pos);
                if (pos >= str.size()) {
                    return false;
                }
                const char delimiter = str[pos++];
                if (delimiter == '}') {
                    return true;
                }
                if (delimiter != ',') {
                    return false;
                }
                skipJsonWhitespace(str, pos);
            }
        }
        return false;
    }

    static bool isStrictJsonDocument(const std::string& str) {
        size_t pos = 0;
        if (!parseStrictValue(str, pos, 0)) {
            return false;
        }
        skipJsonWhitespace(str, pos);
        return pos == str.size();
    }

    static JSON parseValue(const std::string& str, size_t& pos, size_t depth) {
        if (depth > kMaxJsonDepth) {
            pos = str.size();
            return JSON();
        }
        skipWhitespace(str, pos);
        if (pos >= str.size())
            return JSON();

        char c = str[pos];
        if (c == '{')
            return parseObject(str, pos, depth + 1);
        if (c == '[')
            return parseArray(str, pos, depth + 1);
        if (c == '"')
            return parseString(str, pos);
        if (c == 't' || c == 'f')
            return parseBool(str, pos);
        if (c == 'n')
            return parseNull(str, pos);
        if (c == '-' || std::isdigit(c))
            return parseNumber(str, pos);

        return JSON();
    }

    static JSON parseObject(const std::string& str, size_t& pos, size_t depth) {
        JSON obj = JSON::object();
        pos++; // Skip '{'

        skipWhitespace(str, pos);
        if (pos < str.size() && str[pos] == '}') {
            pos++;
            return obj;
        }

        while (pos < str.size()) {
            skipWhitespace(str, pos);
            if (str[pos] != '"')
                break;

            JSON key = parseString(str, pos);
            skipWhitespace(str, pos);
            if (pos >= str.size() || str[pos] != ':')
                break;
            pos++; // Skip ':'

            JSON value = parseValue(str, pos, depth);
            obj.set(key.asString(), value);

            skipWhitespace(str, pos);
            if (pos >= str.size())
                break;
            if (str[pos] == '}') {
                pos++;
                break;
            }
            if (str[pos] == ',') {
                pos++;
            }
        }

        return obj;
    }

    static JSON parseArray(const std::string& str, size_t& pos, size_t depth) {
        JSON arr = JSON::array();
        pos++; // Skip '['

        skipWhitespace(str, pos);
        if (pos < str.size() && str[pos] == ']') {
            pos++;
            return arr;
        }

        while (pos < str.size()) {
            JSON value = parseValue(str, pos, depth);
            arr.push(value);

            skipWhitespace(str, pos);
            if (pos >= str.size())
                break;
            if (str[pos] == ']') {
                pos++;
                break;
            }
            if (str[pos] != ',')
                break; // malformed: anything else would be re-read forever, appending an empty value each turn
            pos++;
        }

        return arr;
    }

    static JSON parseString(const std::string& str, size_t& pos) {
        pos++; // Skip opening '"'
        std::string value;
        while (pos < str.size() && str[pos] != '"') {
            if (str[pos] == '\\' && pos + 1 < str.size()) {
                pos++;
                switch (str[pos]) {
                case 'n':
                    value += '\n';
                    break;
                case 't':
                    value += '\t';
                    break;
                case 'r':
                    value += '\r';
                    break;
                case '"':
                    value += '"';
                    break;
                case '\\':
                    value += '\\';
                    break;
                case 'b':
                    value += '\b';
                    break;
                case 'f':
                    value += '\f';
                    break;
                case 'u': {
                    // Decode \uXXXX to UTF-8 (#1424): our writer emits raw UTF-8 (and \u00XX for C0
                    // controls), but foreign writers (Python json.dump by default) escape every non-ASCII
                    // character, surrogate pairs included. A lone surrogate becomes U+FFFD; a malformed
                    // escape keeps the historical literal passthrough.
                    const auto hexVal = [](char c) -> int {
                        if (c >= '0' && c <= '9') return c - '0';
                        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                        return -1;
                    };
                    const auto parse4 = [&](size_t at, int& out) {
                        if (at + 3 >= str.size()) return false;
                        out = 0;
                        for (size_t d = 0; d < 4; ++d) {
                            const int h = hexVal(str[at + d]);
                            if (h < 0) return false;
                            out = out * 16 + h;
                        }
                        return true;
                    };
                    const auto appendUtf8 = [&value](uint32_t cp) {
                        if (cp < 0x80) {
                            value += static_cast<char>(cp);
                        } else if (cp < 0x800) {
                            value += static_cast<char>(0xC0 | (cp >> 6));
                            value += static_cast<char>(0x80 | (cp & 0x3F));
                        } else if (cp < 0x10000) {
                            value += static_cast<char>(0xE0 | (cp >> 12));
                            value += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                            value += static_cast<char>(0x80 | (cp & 0x3F));
                        } else {
                            value += static_cast<char>(0xF0 | (cp >> 18));
                            value += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
                            value += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                            value += static_cast<char>(0x80 | (cp & 0x3F));
                        }
                    };
                    int cp = 0;
                    if (parse4(pos + 1, cp)) {
                        uint32_t codePoint = 0;
                        size_t consumed = 4;
                        if (cp >= 0xD800 && cp <= 0xDBFF) {
                            int low = 0;
                            if (pos + 10 < str.size() && str[pos + 5] == '\\' && str[pos + 6] == 'u' &&
                                parse4(pos + 7, low) && low >= 0xDC00 && low <= 0xDFFF) {
                                codePoint = 0x10000 + ((static_cast<uint32_t>(cp) - 0xD800) << 10) +
                                            (static_cast<uint32_t>(low) - 0xDC00);
                                consumed = 10;
                            } else {
                                codePoint = 0xFFFD;  // lone high surrogate
                            }
                        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                            codePoint = 0xFFFD;  // lone low surrogate
                        } else {
                            codePoint = static_cast<uint32_t>(cp);
                        }
                        appendUtf8(codePoint);
                        pos += consumed;
                        break;
                    }
                    value += '\\';
                    value += 'u';
                    break;
                }
                default:
                    value += '\\';
                    value += str[pos];
                    break;
                }
            } else {
                value += str[pos];
            }
            pos++;
        }
        if (pos < str.size())
            pos++; // Skip closing '"'
        return JSON(asUtf8(std::move(value)));
    }

    static JSON parseNumber(const std::string& str, size_t& pos) {
        size_t start = pos;
        if (str[pos] == '-')
            pos++;

        // Integer/fractional part
        while (pos < str.size() && (std::isdigit(str[pos]) || str[pos] == '.')) {
            pos++;
        }

        // Optional exponent part (e.g. 1e9, 1.2E-3)
        if (pos < str.size() && (str[pos] == 'e' || str[pos] == 'E')) {
            pos++;
            if (pos < str.size() && (str[pos] == '+' || str[pos] == '-')) {
                pos++;
            }
            while (pos < str.size() && std::isdigit(str[pos])) {
                pos++;
            }
        }

        // [SEC-RTM-013] Guard against malformed number strings that pass
        // character checks but throw from std::stod (e.g. "-.", "1e", ".")
        std::string numStr = str.substr(start, pos - start);
        if (numStr.empty() || numStr == "-" || numStr == "." || numStr == "-." ||
            numStr.back() == 'e' || numStr.back() == 'E' || numStr.back() == '+' ||
            (numStr.size() > 1 && numStr.back() == '-' && numStr[numStr.size()-2] != 'e' && numStr[numStr.size()-2] != 'E')) {
            return JSON(0.0);
        }

        // std::stod honours LC_NUMERIC, so under a comma-decimal locale it read
        // "1.5" as 1 — silent, unbounded truncation of every fractional value
        // in a project on load, with no error to notice. An istringstream
        // imbued with the classic locale is independent of both the C locale
        // and any std::locale::global a host or plugin may have installed.
        std::istringstream stream(numStr);
        stream.imbue(std::locale::classic());
        double value = 0.0;
        stream >> value;
        if (stream.fail()) {
            // "1e1000" is syntactically a number and numerically out of range. Substituting 0.0 made an
            // unrepresentable literal indistinguishable from a real zero, so a reader that validates
            // (Preferences) accepted it and clamped. Infinity is what "not a finite number" catches; the
            // sign still says which way it went out of range.
            return JSON(numStr.front() == '-' ? -std::numeric_limits<double>::infinity()
                                              : std::numeric_limits<double>::infinity());
        }
        return JSON(value);
    }

    static JSON parseBool(const std::string& str, size_t& pos) {
        if (str.substr(pos, 4) == "true") {
            pos += 4;
            return JSON(true);
        }
        if (str.substr(pos, 5) == "false") {
            pos += 5;
            return JSON(false);
        }
        return JSON();
    }

    static JSON parseNull(const std::string& str, size_t& pos) {
        if (str.substr(pos, 4) == "null") {
            pos += 4;
        }
        return JSON();
    }
};

} // namespace Aestra
