#pragma once
#include "database.hpp"
#include <variant>
namespace gem {
inline bool identifier(const Field &f) { return f.integer() && f.number >= 0; }
inline bool numberOrNull(const Field &f) { return f.nil() || f.integer(); }
inline string decode(const Field &f) { return f.text() ? utf8(f.bytes) : ""; }
inline bool asString(const Field &f, string &out, bool nullable = false) {
    if (nullable && f.nil()) {
        out.clear();
        return true;
    }
    if (!f.text() || f.bytes.size() > 65535)
        return false;
    out = decode(f);
    return out.find("\xef\xbf\xbd") == string::npos;
}
inline int primary(int64_t key, const Field &f) {
    if (f.nil())
        return key >= 0 && key <= INT_MAX ? int(key) : -1;
    return f.value(-1);
}
using Arg = variant<monostate, bool, int, string>;
struct Call {
    int target = 0, method = -1;
    vector<Arg> args;
    u8 prefix = 0, end = 0;
    bool integer(size_t i) const { return i < args.size() && holds_alternative<int>(args[i]); }
    bool text(size_t i) const { return i < args.size() && holds_alternative<string>(args[i]); }
    bool nil(size_t i) const { return i >= args.size() || holds_alternative<monostate>(args[i]); }
    int number(size_t i, int other = 0) const { return integer(i) ? get<int>(args[i]) : other; }
    string str(size_t i) const { return text(i) ? get<string>(args[i]) : string(); }
};
using Block = vector<Call>;
struct Symbols {
    map<int, string> atoms;
    size_t calls = 0;
    string error;
    bool fail(string s) {
        if (error.empty())
            error = std::move(s);
        return false;
    }
    bool atomTable(Database &db) {
        return db.read(
            "AtomTable", 2,
            [&](int64_t key, const Row &r) {
                auto id = primary(key, r[0]);
                string text;
                return id >= 0 && asString(r[1], text) && atoms.emplace(id, std::move(text)).second;
            },
            false);
    }
    // A target can receive multiple consecutive invocations. The low bits of
    // the call byte are its arity. Names are indices into this game's AtomTable.
    bool parse(const Field &source, Block &output) {
        if (!source.blob() || source.bytes.empty() || source.bytes.size() > 65536)
            return false;
        auto p = reinterpret_cast<const u8 *>(source.bytes.data());
        auto end = p + source.bytes.size();
        int target = -1;
        while (p < end) {
            if (++calls > 400000 || output.size() >= 2048)
                return false;
            auto &call = output.emplace_back();
            if (*p == 0x40 || *p == 0x60) {
                if (end - p < 10 || target != -1)
                    return false;
                call.prefix = *p++;
                target = int32_t(be32(p));
                p += 4;
                if (!atoms.contains(target))
                    return false;
            }
            if (target == -1 || end - p < 5 || *p < 0x80 || *p > 0x90)
                return false;
            call.target = target;
            auto n = *p++ - 128;
            call.method = int32_t(be32(p));
            p += 4;
            if (call.method != -1 && !atoms.contains(call.method))
                return false;
            call.args.reserve(n);
            for (int i = 0; i < n; ++i) {
                if (p == end)
                    return false;
                switch (*p++) {
                case 0:
                    call.args.emplace_back(monostate{});
                    break;
                case 1:
                    if (p == end || *p > 1)
                        return false;
                    call.args.emplace_back(*p++ != 0);
                    break;
                case 2:
                    if (end - p < 4)
                        return false;
                    call.args.emplace_back(int32_t(be32(p)));
                    p += 4;
                    break;
                case 3: {
                    auto e = find(p, end, u8(0));
                    if (e == end || e - p > 8192)
                        return false;
                    auto text = utf8(string_view(reinterpret_cast<const char *>(p), size_t(e - p)));
                    if (text.find("\xef\xbf\xbd") != string::npos)
                        return false;
                    call.args.emplace_back(std::move(text));
                    p = e + 1;
                    break;
                }
                default:
                    return false;
                }
            }
            if (p < end && (*p == 0x20 || *p == 0x30)) {
                call.end = *p++;
                target = -1;
            }
        }
        return target == -1;
    }
};
} // namespace gem
