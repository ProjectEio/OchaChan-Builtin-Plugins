#pragma once
#include "package.hpp"
#include "runtime/scene_state.hpp"
namespace xuse {
using namespace ocha::playback;

inline string decode(const u8 *data, u32 n) {
    if (n > 4096)
        return {};
    string raw(n, '\0');
    for (u32 j = 0; j < n; ++j) {
        auto byte = data[j] ^ 0x53;
        if (byte < 32 && byte != 10 && byte != 13)
            return {};
        raw[j] = char(byte);
    }
    return utf8(raw);
}

// A sub-block is referenced by one operand, in stream order. Keep symbols
// and addresses on the original eight-byte grid until all units are linked.
struct Unit {
    struct Op {
        u32 kind = 0, arg = 0, value = 0;
        u32 a() const { return value & 65535; }
        u32 b() const { return value >> 16; }
        int integer() const { return int32_t(value); }
    };
    struct Line {
        string text;
        u32 index = 0, voice = 0;
        bool spoken = false;
        vector<string> notes;
    };
    struct Symbol {
        u32 offset;
        string name;
    };
    array<vector<Symbol>, 3> tables;
    vector<Op> rows;
    vector<u32> next;
    array<map<string, u32>, 3> locations;
    size_t operations = 0;
    bool organize() {
        next.resize(rows.size(), UINT32_MAX);
        for (current = 0; current < rows.size();) {
            const auto &cmd = rows[current];
            if (cmd.kind >= 2 && cmd.kind <= 9)
                return bad("孤立的操作数");
            u32 end = current + 1;
            while (end < rows.size() && rows[end].kind >= 2 && rows[end].kind <= 9)
                ++end;
            u32 n = cmd.arg == 65535 ? 0 : cmd.arg;
            switch (cmd.kind) {
            case 0x0d:
            case 0x21:
            case 0x22:
            case 0x23:
            case 0x24:
                n = 2;
                break;
            case 0x31:
                n = 3;
                break;
            case 0x34:
                n = 4;
                break;
            case 0x43:
                n = 6;
                break;
            case 0x117:
                n = 2;
                break;
            case 0x11c:
                n = 3;
                break;
            }
            if (n > 4096 || n != end - current - 1)
                return bad("命令参数数目不符 " + to_string(cmd.kind));
            next[current] = end;
            ++operations;
            current = end;
        }
        for (size_t n = 0; n < tables.size(); ++n) {
            for (auto &symbol : tables[n]) {
                u32 target = symbol.offset / 8;
                if (symbol.offset % 8 || target >= next.size() || next[target] == UINT32_MAX ||
                    !locations[n].emplace(lower(symbol.name), target).second)
                    return bad("符号偏移无效");
            }
        }
        return true;
    }
    map<u32, string> strings;
    map<u32, Line> lines;
    string error;
    u32 current = 0;
    bool nori = false;
    bool bad(const string &why) {
        if (error.empty())
            error = "CD3 " + to_string(current * 8) + " " + why;
        return false;
    }
    bool symbolBlock(const Bytes &b, u32 &cursor, unsigned i) {
        u32 count = le(b.data() + 8 + i * 8), length = le(b.data() + 12 + i * 8);
        if (cursor + 2 > b.size() || length > b.size() - cursor - 2 || count > 65536)
            return false;
        auto limit = cursor + length;
        uint16_t check = 0;
        for (u32 j = 0; j < count; ++j) {
            if (limit - cursor < 8)
                return false;
            auto p = b.data() + cursor;
            auto n = le(p + 4) ^ 0x53535353u;
            if (!n || n > limit - cursor - 8 || n > 4096)
                return false;
            auto name = decode(p + 8, n);
            if (name.empty())
                return false;
            tables[i].push_back({le(p), std::move(name)});
            for (u32 a = 0; a < 8 + n; ++a)
                check = ocha::pack::xuseCrc(check, b[cursor++] ^ (a < 4 ? 0 : 0x53));
        }
        if (cursor != limit ||
            ocha::pack::xuseCrc(ocha::pack::xuseCrc(check, b[cursor]), b[cursor + 1]))
            return false;
        cursor += 2;
        return true;
    }
    bool message(u32 pc, const u8 *data) {
        auto &r = rows[pc];
        u32 count = r.a(), extra = r.b();
        if (!count || count > 128 || extra > 128 || r.arg != count + extra + 1 ||
            r.arg >= rows.size() - pc)
            return false;
        auto &meta = rows[pc + 1];
        if (meta.kind != 3 || meta.arg > 1)
            return false;
        Line result;
        result.index = le(data + meta.value);
        result.voice = le(data + meta.value + 4);
        result.spoken = r.kind == 0x3c;
        bool named = meta.arg || result.spoken;
        if (named && count < 2)
            return false;
        for (u32 i = 0; i < count; ++i) {
            auto key = pc + 2 + i;
            if (rows[key].kind != 5)
                return false;
            auto &s = strings.at(key);
            if (result.text.size() + s.size() > 16384)
                return false;
            if (!result.text.empty())
                result.text += '\n';
            if (i == 0 && named && !s.empty())
                result.text += "【" + s + "】";
            else
                result.text += s;
        }
        if (result.text.empty())
            return false;
        for (u32 i = 0; i < extra; ++i) {
            auto &note = rows[pc + 2 + count + i];
            if (note.kind != 3 || note.arg != 65535)
                return false;
            auto raw = data + note.value;
            auto str = decode(raw + 12, le(raw + 8) ^ 0x53535353u);
            if (str.empty())
                return false;
            result.notes.push_back(std::move(str));
        }
        lines.emplace(pc, std::move(result));
        return true;
    }
    bool parse(const Bytes &b) {
        using ocha::pack::xuseValid;
        if (b.size() < 52 || b.size() > 32u << 20)
            return bad("文件长度无效");
        nori = !memcmp(b.data(), "NORI", 4);
        if ((!nori && memcmp(b.data(), "SMK ", 4)) || le(b.data() + 4) != 65536 ||
            !xuseValid(b.data(), 42))
            return bad("头校验失败");
        u32 cursor = 42;
        for (u32 i = 0; i < 3; ++i)
            if (!symbolBlock(b, cursor, i))
                return bad("符号表无效 " + to_string(i));
        auto size = le(b.data() + 32), length = le(b.data() + 36);
        if (size % 8 || size / 8 > 262144 || u64(cursor) + size + 4 + length != b.size())
            return bad("指令区长度无效");
        auto code = b.data() + cursor, data = code + size + 2;
        if (!xuseValid(code, size + 2) || !xuseValid(data, length + 2))
            return bad("指令或数据校验失败");
        u32 used = 0;
        for (current = 0; current < size / 8; ++current) {
            auto p = code + current * 8;
            Op r{le16(p), le16(p + 2), le(p + 4)};
            rows.push_back(r);
            if (r.kind != 3 && r.kind != 5)
                continue;
            if (used != r.value)
                return bad("数据区偏移无效");
            if (r.kind == 5) {
                if (r.arg > length - used)
                    return bad("字符串越界");
                string value = decode(data + used, r.arg);
                if (r.arg && value.empty())
                    return bad("字符串无效");
                strings.emplace(current, std::move(value));
                used += r.arg;
            } else {
                if (length - used < 8)
                    return bad("对话头越界");
                used += 8;
                if (r.arg == 65535) {
                    if (length - used < 4)
                        return bad("注音头越界");
                    auto n = le(data + used) ^ 0x53535353u;
                    used += 4;
                    if (n > length - used || n > 4096)
                        return bad("注音越界");
                    used += n;
                }
            }
        }
        if (used != length)
            return bad("数据区多余字节");
        for (current = 0; current < rows.size(); ++current) {
            auto &r = rows[current];
            if (r.kind == 1 || r.kind == 0x3c) {
                if (!message(current, data))
                    return bad("对话操作数无效");
                current += r.arg;
            }
        }
        return organize();
    }
};
} // namespace xuse
