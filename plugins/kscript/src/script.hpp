#pragma once
#include "package.hpp"
#include "runtime/scene_state.hpp"
#include <bit>
#include <charconv>
#include <memory>
#include <span>
#include <variant>
namespace kscript {
using namespace std;
using namespace ocha::playback;
using BytesView = span<const u8>;

inline string decode932(BytesView b) {
    if (b.empty())
        return {};
    auto v = utf8(string_view(reinterpret_cast<const char *>(b.data()), b.size()));
    if (v.find('\0') != v.npos || v.find("\xef\xbf\xbd") != v.npos)
        return {};
    return v;
}
inline bool identifier(string_view key) {
    return !key.empty() && key.size() <= 128 && key != "." && key != ".." &&
           key.find_first_of(":/\\\n\r\t") == key.npos;
}
struct Cursor {
    BytesView data;
    size_t pos = 0;
    bool sub(size_t n, BytesView &bytes) {
        if (n > data.size() - pos)
            return false;
        bytes = data.subspan(pos, n);
        pos += n;
        return true;
    }
    bool byte(u8 &x) {
        if (pos == data.size())
            return false;
        x = data[pos++];
        return true;
    }
    bool number(u32 &x, unsigned n = 4) {
        BytesView bytes;
        if (!sub(n, bytes))
            return false;
        if (n == 1)
            x = bytes[0];
        else if (n == 2)
            x = le16(bytes.data());
        else if (n == 4)
            x = le(bytes.data());
        else
            return false;
        return true;
    }
};
struct Instruction;
enum class Tag : u8 { Text = 2, Invoke = 3, Operator = 4, Address = 6, Symbol = 7, Number = 17 };
struct Atom {
    Tag kind = Tag::Number;
    u32 n = 0;
    string symbol;
    unique_ptr<Instruction> child;
};
using Expr = vector<Atom>;
struct Instruction {
    u32 offset = 0;
    u8 op = 0;
    vector<Expr> args;
};
struct Script {
    vector<Instruction> code;
    map<string, u32> symbols;
    vector<string> texts;
    map<u32, size_t> index;
    u32 codeSize = 0;
    size_t tokens = 0;
    string error;
    bool fail(string s) {
        error = "KScript " + std::move(s);
        return false;
    }
    bool command(Cursor &r, Instruction &op, unsigned nesting = 0) {
        if (nesting > 12)
            return false;
        op.offset = u32(r.pos);
        u8 argc;
        if (!r.byte(op.op) || !r.byte(argc) || argc > 32)
            return false;
        op.args.resize(argc);
        for (auto &e : op.args) {
            u8 n;
            if (!r.byte(n) || !n || (tokens += n) > 2000000 || n > r.data.size() - r.pos)
                return false;
            e.resize(n);
            for (auto &atom : e) {
                u8 type;
                if (!r.byte(type))
                    return false;
                atom.kind = Tag(type);
                switch (type) {
                case 0x11:
                case 0x21:
                case 0x41:
                    atom.kind = Tag::Number;
                    if (!r.number(atom.n, type >> 4))
                        return false;
                    if (type == 0x11)
                        atom.n = u32(int32_t(int8_t(atom.n)));
                    if (type == 0x21)
                        atom.n = u32(int32_t(int16_t(atom.n)));
                    break;
                case 2:
                    if (!r.number(atom.n) || atom.n >= texts.size())
                        return false;
                    break;
                case 3:
                    atom.child = make_unique<Instruction>();
                    if (!command(r, *atom.child, nesting + 1))
                        return false;
                    break;
                case 4:
                    if (!r.number(atom.n, 1) || atom.n > 25)
                        return false;
                    break;
                case 6:
                    if (!r.number(atom.n) || atom.n > codeSize)
                        return false;
                    break;
                case 7: {
                    u8 length = 0;
                    BytesView s;
                    if (!r.byte(length) || !r.sub(length, s) ||
                        !identifier(atom.symbol = decode932(s)))
                        return false;
                    break;
                }
                default:
                    return false;
                }
            }
        }
        return true;
    }
    bool check(const Instruction &op, bool nested = false) const {
        auto n = op.args.size();
        auto single = [&](size_t i, Tag type) {
            return i < n && op.args[i].size() == 1 && op.args[i][0].kind == type;
        };
        if (nested) {
            switch (op.op) {
            case 10:
            case 11:
            case 86:
            case 89:
            case 90:
                if (n != 1)
                    return false;
                break;
            case 34:
            case 37:
            case 54:
            case 63:
            case 73:
                if (n != 2)
                    return false;
                break;
            case 61:
            case 74:
                if (n != 3)
                    return false;
                break;
            case 65:
                if (n != 0)
                    return false;
                break;
            default:
                return false;
            }
        } else {
            switch (op.op) {
            case 0:
            case 2:
            case 3:
                if (n != 2 || !single(1, Tag::Address))
                    return false;
                break;
            case 1:
            case 4:
            case 6:
                if (n != 1 || !single(0, Tag::Address))
                    return false;
                break;
            case 5:
                if (n != 1 || !single(0, Tag::Symbol))
                    return false;
                break;
            case 7:
                if (!single(0, Tag::Symbol))
                    return false;
                break;
            case 8:
            case 13:
            case 24:
            case 45:
            case 47:
            case 51:
            case 52:
            case 60:
            case 68:
            case 69:
                if (n)
                    return false;
                break;
            case 10:
            case 11:
                if (n != 2 && (n != 1 || op.op == 10))
                    return false;
                if (n == 2 && (op.args[1].size() < 2 || op.args[1][0].kind != Tag::Operator ||
                               op.args[1][0].n != 25))
                    return false;
                break;
            case 19:
            case 48:
            case 50:
            case 57:
            case 58:
            case 59:
            case 67:
                if (n != 1)
                    return false;
                break;
            case 18:
            case 22:
            case 25:
            case 28:
            case 29:
            case 46:
            case 55:
            case 62:
            case 64:
            case 70:
            case 75:
                if (n != 2)
                    return false;
                break;
            case 21:
            case 23:
            case 27:
            case 32:
            case 41:
            case 43:
            case 44:
            case 66:
            case 82:
                if (n != 3)
                    return false;
                break;
            case 39:
                if (n != 3 && n != 4)
                    return false;
                break;
            case 31:
            case 53:
            case 81:
                if (n != 4)
                    return false;
                break;
            case 33:
            case 49:
            case 76:
                if (n != 5)
                    return false;
                break;
            case 30:
            case 36:
            case 72:
            case 79:
            case 80:
                if (n != 7)
                    return false;
                break;
            default:
                return false;
            }
        }
        for (size_t i = 0; i < n; ++i) {
            auto &e = op.args[i];
            bool rhs = !nested && (op.op == 10 || op.op == 11) && i == 1;
            if (e.empty() || e.size() % 2 == size_t(rhs))
                return false;
            for (size_t j = 0; j < e.size(); ++j) {
                auto &t = e[j];
                if ((t.kind == Tag::Operator) != (bool(j % 2) != rhs))
                    return false;
                if (t.kind == Tag::Operator) {
                    if (!j && rhs)
                        continue;
                    if (t.n != 6 && (t.n < 10 || t.n > 15))
                        return false;
                }
                if (t.kind == Tag::Invoke && !check(*t.child, true))
                    return false;
                if (t.kind == Tag::Address && (nested || e.size() != 1 || !index.contains(t.n)))
                    return false;
            }
        }
        return true;
    }
    bool parse(BytesView bytes) {
        if (bytes.size() < 12 || bytes.size() > 32u << 20)
            return fail("SNR 长度无效");
        Cursor r{bytes};
        BytesView body;
        u32 count = 0;
        if (!r.number(codeSize) || !codeSize || !r.sub(codeSize, body) || !r.number(count) ||
            count > 300000 || u64(r.pos) + 4ull * count > bytes.size())
            return fail("SNR 段表损坏");
        auto data = bytes.subspan(r.pos + size_t(count) * 4);
        size_t previous = 0;
        texts.reserve(count);
        for (u32 i = 0; i < count; ++i) {
            u32 end = 0;
            if (!r.number(end) || end <= previous || end > data.size() || data[end - 1] ||
                end - previous > 65536)
                return fail("SNR 文本边界无效");
            auto value = decode932(data.subspan(previous, end - previous - 1));
            if (value.empty() && end - previous != 1)
                return fail("SNR 文本编码无效");
            texts.push_back(std::move(value));
            previous = end;
        }
        if (previous != data.size())
            return fail("SNR 多余数据");
        Cursor pc{body};
        while (pc.pos < body.size()) {
            if (code.size() >= 300000)
                return fail("SNR 指令数量过多");
            index.emplace(u32(pc.pos), code.size());
            code.emplace_back();
            if (!command(pc, code.back()))
                return fail("SNR 无效操作数，偏移 " + to_string(code.back().offset));
        }
        index.emplace(codeSize, code.size());
        for (auto &c : code)
            if (!check(c))
                return fail("SNR 不支持的指令、表达式或跳转，偏移 " + to_string(c.offset));
        return true;
    }
};
} // namespace kscript
