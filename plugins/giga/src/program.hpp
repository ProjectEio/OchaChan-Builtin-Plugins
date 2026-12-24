#pragma once
#include "archive_index.hpp"
#include "runtime/scene_state.hpp"
#include "inflate_zlib.hpp"

namespace giga {
using namespace ocha::playback;
using ocha::pack::be32;
using ocha::pack::be64;

// MOA stores four big-endian typed lists inside the little-endian ZMOA file.
// Keep token lists intact. An opcode's 64-bit value can also be a signed literal.
enum Symbol : u32 {
    Call = 1,
    Object = 2,
    Integer = 3,
    Literal = 5,
    Null = 6,
    Label = 0x10007,
    Body = 8,
    Variable = 9,
    Halt = 17,
    Semicolon = 34,
    Comma = 35,
    Left = 40,
    Right = 41,
    Macro = 0x50007,
    Named = 0x60009,
    Reference = 0x10009,
    External = 0x90009
};
struct Token {
    u32 kind = 0, flags = 0;
    u64 bits = 0;
    u32 destination = UINT32_MAX, condition = UINT32_MAX, position = UINT32_MAX;
    string spelling;
    bool punct(u32 id) const { return kind == id && flags == 0; }
    bool isString() const {
        return kind == Literal && (flags == 4 || flags == 0 || (flags == 5 && bits == UINT64_MAX));
    }
    bool isName() const {
        return (kind == Variable || kind == Named || kind == Reference || kind == External) &&
               (flags == 4 || (flags == 5 && bits == UINT64_MAX)) && !spelling.empty();
    }
    bool isLabel() const {
        return (kind == Label || kind == Reference || kind == Macro || kind == Literal) &&
               (flags == 4 || (flags == 5 && bits == UINT64_MAX)) && !spelling.empty();
    }
};
struct Declaration {
    string name, file;
    u32 line = 0, slot = 0, attributes = 0, kind = 0;
};
using Row = vector<Token>;
struct Source {
    string file;
    vector<Declaration> labels, vars;
    vector<Row> rows;
};
struct Stream {
    const Bytes &data;
    size_t pos = 0;
    bool tag(u8 expected) {
        if (pos == data.size() || data[pos] != expected)
            return false;
        ++pos;
        return true;
    }
    bool value(u8 kind, u32 &v) {
        if (!tag(kind) || data.size() - pos < 4)
            return false;
        v = be32(data.data() + pos);
        pos += 4;
        return true;
    }
    bool number(u8 kind, u32 expected) {
        u32 v;
        return value(kind, v) && v == expected;
    }
    bool list(u32 &count) { return value(0x20, count) && count <= 65536; }
    bool stringValue(string &s) {
        u32 n;
        bool sjis = pos < data.size() && data[pos] == 0x18;
        if (!value(sjis ? 0x18 : 0x1a, n) || n > 16384 || n >= data.size() - pos || data[pos + n])
            return false;
        const auto *p = data.data() + pos;
        if (sjis) {
            string_view bytes(reinterpret_cast<const char *>(p), n);
            if (bytes.find(char(0)) != string_view::npos)
                return false;
            s = utf8(bytes);
            pos += n + 1;
            return s.find("\xef\xbf\xbd") == s.npos;
        }
        for (u32 i = 0; i < n;) {
            u8 lead = p[i++];
            if (!lead)
                return false;
            if (lead < 128)
                continue;
            if (lead < 0xc2 || lead > 0xf4)
                return false;
            unsigned len = lead < 0xe0 ? 1 : lead < 0xf0 ? 2 : 3;
            if (n - i < len || (lead == 0xe0 && p[i] < 0xa0) || (lead == 0xed && p[i] >= 0xa0) ||
                (lead == 0xf0 && p[i] < 0x90) || (lead == 0xf4 && p[i] >= 0x90))
                return false;
            while (len--)
                if ((p[i++] & 0xc0) != 0x80)
                    return false;
        }
        s.assign(reinterpret_cast<const char *>(p), n);
        pos += n + 1;
        return true;
    }

    bool declarations(vector<Declaration> &out, bool variables) {
        u32 count;
        if (!list(count))
            return false;
        for (u32 i = 0; i < count; ++i) {
            Declaration d;
            if (!stringValue(d.name) || d.name.empty() || !value(5, d.line) || !value(5, d.slot) ||
                (variables && !value(6, d.attributes)) || !stringValue(d.file) || !value(5, d.kind))
                return false;
            out.push_back(std::move(d));
        }
        return tag(0x21);
    }
    bool token(Token &v) {
        if (!value(0x15, v.flags) || (v.flags & ~7u) || !value(6, v.kind))
            return false;
        if (v.flags & 1) {
            if (!tag(7) || data.size() - pos < 8)
                return false;
            v.bits = be64(data.data() + pos);
            pos += 8;
        }
        if (v.flags & 2) {
            array<u32, 8> loc{};
            for (auto &part : loc)
                if (!value(5, part))
                    return false;
            if (loc[1] || loc[4] || loc[5] != UINT32_MAX || loc[6] || loc[7] != UINT32_MAX)
                return false;
            v.destination = loc[0];
            v.condition = loc[2];
            v.position = loc[3];
        }
        return !(v.flags & 4) || stringValue(v.spelling);
    }
};
struct Program {
    vector<Source> sources;
    struct Function {
        string name;
        u32 pair, type;
    };
    map<u32, vector<Function>> functions;
    string function(const Token &v) const {
        if (v.kind != Call || (v.flags != 1 && v.flags != 5) || v.bits > UINT32_MAX)
            return {};
        auto it = functions.find(u32(v.bits));
        if (it == functions.end())
            return {};
        if (v.flags == 1)
            return it->second.size() == 1 ? it->second.front().name : string{};
        for (auto &f : it->second)
            if (f.name == v.spelling)
                return f.name;
        return {};
    }
    vector<Declaration> labels, variables;
    string issue;
    bool fail(string reason) {
        if (issue.empty())
            issue = std::move(reason);
        return false;
    }
    bool program(Stream &s) {
        u32 count;
        if (!s.declarations(labels, false) || !s.declarations(variables, true) || !s.list(count))
            return false;
        for (u32 i = 0; i < count; ++i) {
            string name;
            u32 id, peer, type;
            if (!s.stringValue(name) || name.empty() || name.size() > 128 || !s.value(5, id) ||
                !s.value(5, peer) || !s.value(5, type) || !type || type > 3 ||
                ((type == 1) != (peer == UINT32_MAX)))
                return false;
            auto &entries = functions[id];
            if (entries.size() >= 64 || any_of(entries.begin(), entries.end(),
                                               [&](auto &item) { return item.name == name; }))
                return false;
            entries.push_back({std::move(name), peer, type});
        }
        for (auto &[id, entries] : functions)
            for (auto &fn : entries) {
                if (fn.type == 1)
                    continue;
                auto peer = functions.find(fn.pair);
                if (peer == functions.end() ||
                    none_of(peer->second.begin(), peer->second.end(), [&](auto &item) {
                        return item.type + fn.type == 5 && item.pair == id;
                    }))
                    return false;
            }
        if (!s.tag(0x21) || !s.list(count) || !count || count > 8192)
            return false;
        set<string> names;
        size_t lines = 0, tokens = 0;
        for (u32 index = 0; index < count; ++index) {
            Source file;
            u32 n;
            if (!s.stringValue(file.file) || file.file.empty() || file.file.size() > 1024 ||
                !names.insert(resourceName(file.file)).second ||
                !s.declarations(file.labels, false) || !s.declarations(file.vars, true) ||
                !s.value(0x20, n) || (lines += n) > 600000)
                return false;
            for (u32 i = 0; i < n; ++i) {
                u32 size;
                if (!s.list(size) || size > 4096 || (tokens += size) > 1500000)
                    return false;
                Row row(size);
                for (auto &v : row)
                    if (!s.token(v))
                        return false;
                if (!s.tag(0x21))
                    return false;
                file.rows.push_back(std::move(row));
            }
            if (!s.tag(0x21))
                return false;
            sources.push_back(std::move(file));
        }
        if (!lines || !s.tag(0x21))
            return false;
        if (s.pos == s.data.size())
            return true;
        string marker;
        return s.stringValue(marker) && marker == "END_MARKER" && s.pos == s.data.size();
    }
    bool load(const Bytes &input) {
        auto h = input.data();
        if (input.size() < 34 || memcmp(h, "ZMOA", 4) || le(h + 4) || le(h + 8) || le(h + 12) ||
            le(h + 16) != 100 || !le(h + 20) || le(h + 24) != input.size() - 28)
            return fail("ZMOA 文件头或长度无效");
        Bytes payload;
        if (!ocha::codec::inflateZlib(h + 28, input.size() - 28, payload, le(h + 20), 32u << 20,
                                      true))
            return fail("ZMOA 压缩流无效");
        Stream s{payload};
        return program(s) || fail("MOA 声明或指令块无效，偏移 " + to_string(s.pos));
    }
};
} // namespace giga
