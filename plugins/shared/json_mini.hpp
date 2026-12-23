#pragma once
#include "runtime/resources.hpp"
#include <cctype>
#include <charconv>
#include <cmath>

namespace ocha::playback {
namespace json_mini {

struct Value {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    bool b = false;
    double n = 0;
    string s;
    vector<Value> arr;
    vector<pair<string, Value>> obj;

    const Value *get(string_view key) const {
        if (type != Object)
            return nullptr;
        for (const auto &[k, v] : obj)
            if (k == key)
                return &v;
        return nullptr;
    }
    const Value *at(size_t i) const { return type == Array && i < arr.size() ? &arr[i] : nullptr; }
    string str() const {
        if (type == String)
            return s;
        if (type == Number) {
            if (floor(n) == n && fabs(n) < 1e15)
                return to_string(static_cast<long long>(n));
            return to_string(n);
        }
        if (type == Bool)
            return b ? "true" : "false";
        return {};
    }
};

struct Parser {
    const char *p, *end;
    int depth = 0;

    void ws() {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n'))
            ++p;
    }
    static void appendUtf8(string &out, uint32_t cp) {
        if (cp < 0x80) {
            out += char(cp);
        } else if (cp < 0x800) {
            out += char(0xc0 | (cp >> 6));
            out += char(0x80 | (cp & 63));
        } else if (cp < 0x10000) {
            out += char(0xe0 | (cp >> 12));
            out += char(0x80 | ((cp >> 6) & 63));
            out += char(0x80 | (cp & 63));
        } else if (cp <= 0x10ffff) {
            out += char(0xf0 | (cp >> 18));
            out += char(0x80 | ((cp >> 12) & 63));
            out += char(0x80 | ((cp >> 6) & 63));
            out += char(0x80 | (cp & 63));
        }
    }
    bool parseHex4(uint32_t &out) {
        if (end - p < 4)
            return false;
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            char c = *p++;
            v <<= 4;
            if (c >= '0' && c <= '9')
                v |= uint32_t(c - '0');
            else if (c >= 'a' && c <= 'f')
                v |= uint32_t(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                v |= uint32_t(c - 'A' + 10);
            else
                return false;
        }
        out = v;
        return true;
    }
    bool parseString(string &out) {
        if (p >= end || *p != '"')
            return false;
        ++p;
        out.clear();
        while (p < end) {
            char c = *p++;
            if (c == '"')
                return true;
            if (c == '\\') {
                if (p >= end)
                    return false;
                char e = *p++;
                switch (e) {
                case '"':
                    out += '"';
                    break;
                case '\\':
                    out += '\\';
                    break;
                case '/':
                    out += '/';
                    break;
                case 'b':
                    out += '\b';
                    break;
                case 'f':
                    out += '\f';
                    break;
                case 'n':
                    out += '\n';
                    break;
                case 'r':
                    out += '\r';
                    break;
                case 't':
                    out += '\t';
                    break;
                case 'u': {
                    uint32_t cp = 0;
                    if (!parseHex4(cp))
                        return false;
                    if (cp >= 0xd800 && cp <= 0xdbff && end - p >= 6 && p[0] == '\\' &&
                        p[1] == 'u') {
                        p += 2;
                        uint32_t lo = 0;
                        if (parseHex4(lo) && lo >= 0xdc00 && lo <= 0xdfff)
                            cp = 0x10000 + (((cp - 0xd800) << 10) | (lo - 0xdc00));
                    }
                    appendUtf8(out, cp);
                    break;
                }
                default:
                    out += e;
                    break;
                }
            } else {
                out += c;
            }
        }
        return false;
    }
    bool parseValue(Value &out) {
        if (++depth > 96)
            return false;
        ws();
        bool ok = false;
        if (p < end) {
            char c = *p;
            if (c == '"') {
                out.type = Value::String;
                ok = parseString(out.s);
            } else if (c == '[') {
                ++p;
                out.type = Value::Array;
                ws();
                if (p < end && *p == ']') {
                    ++p;
                    ok = true;
                } else {
                    while (p < end) {
                        Value elem;
                        if (!parseValue(elem))
                            break;
                        out.arr.push_back(std::move(elem));
                        ws();
                        if (p < end && *p == ',') {
                            ++p;
                            continue;
                        }
                        if (p < end && *p == ']') {
                            ++p;
                            ok = true;
                        }
                        break;
                    }
                }
            } else if (c == '{') {
                ++p;
                out.type = Value::Object;
                ws();
                if (p < end && *p == '}') {
                    ++p;
                    ok = true;
                } else {
                    while (p < end) {
                        ws();
                        string key;
                        if (!parseString(key))
                            break;
                        ws();
                        if (p >= end || *p != ':')
                            break;
                        ++p;
                        Value val;
                        if (!parseValue(val))
                            break;
                        out.obj.emplace_back(std::move(key), std::move(val));
                        ws();
                        if (p < end && *p == ',') {
                            ++p;
                            continue;
                        }
                        if (p < end && *p == '}') {
                            ++p;
                            ok = true;
                        }
                        break;
                    }
                }
            } else if (end - p >= 4 && !memcmp(p, "true", 4)) {
                out.type = Value::Bool;
                out.b = true;
                p += 4;
                ok = true;
            } else if (end - p >= 5 && !memcmp(p, "false", 5)) {
                out.type = Value::Bool;
                out.b = false;
                p += 5;
                ok = true;
            } else if (end - p >= 4 && !memcmp(p, "null", 4)) {
                out.type = Value::Null;
                p += 4;
                ok = true;
            } else if (c == '-' || (c >= '0' && c <= '9')) {
                char *numEnd = nullptr;
                out.n = strtod(p, &numEnd);
                if (numEnd > p && isfinite(out.n)) {
                    out.type = Value::Number;
                    p = numEnd;
                    ok = true;
                }
            }
        }
        --depth;
        return ok;
    }
};

inline bool parse(string_view src, Value &out) {
    if (src.starts_with("\xef\xbb\xbf"))
        src.remove_prefix(3);
    Parser parser{src.data(), src.data() + src.size()};
    if (!parser.parseValue(out))
        return false;
    parser.ws();
    return parser.p == parser.end;
}

} // namespace json_mini
} // namespace ocha::playback
