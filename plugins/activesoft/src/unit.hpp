#pragma once
#include "archive_index.hpp"
#include "runtime/reader.hpp"

namespace activesoft {
using namespace ocha::playback;

// A98SYS HGO. The function table is LE. The bytecode uses BE opcodes,
// signed base-255 integers and byte offsets from the end of the table.
// See misc_game-chs/HGO_FILE.py, cov_int.py and opdict.py.
inline constexpr u32 absent = UINT32_MAX;
struct Token {
    u32 op = 0, at = 0, target = absent;
    int32_t number = 0;
    unsigned arity = 0;
    bool indirect = false;
    string text;
    vector<Token> args;
};
struct Cursor {
    const u8 *code;
    u32 pos, limit;
    u32 budget = 0;
    u32 peek() const { return limit - pos < 2 ? absent : (u32(code[pos]) << 8) | code[pos + 1]; }
    bool integer(int32_t &out) {
        if (limit - pos < 4)
            return false;
        int64_t n = 0;
        for (int i = 3; i >= 0; --i)
            n = n * 255 + code[pos + i];
        pos += 4;
        n -= 0xfe0200;
        out = int32_t(n % 2 ? -(n + 1) / 2 : n / 2);
        return true;
    }
    bool address(Token &token) {
        int32_t n;
        if (!integer(n) || (n < 0 && !(n == -1 && (token.op == 0x111e || token.op == 0x111f))))
            return false;
        token.target = u32(n);
        return true;
    }
    bool stringArg(string &s, u32 maxSize = 4096, bool allowEmpty = false) {
        auto begin = pos;
        while (pos < limit && code[pos] && pos - begin <= maxSize)
            ++pos;
        if (pos == limit || pos - begin > maxSize || (pos == begin && !allowEmpty))
            return false;
        s = utf8({reinterpret_cast<const char *>(code + begin), pos - begin});
        ++pos;
        return (!s.empty() || allowEmpty) && s.find("\xef\xbf\xbd") == string::npos;
    }
    bool name(string &s) { return stringArg(s, 128) && (s[0] == '_' || s[0] == '@'); }
    bool operand(Token &t, bool allowEmpty = false) {
        if (peek() == 0x120) {
            pos += 2;
            t.indirect = true;
            return name(t.text);
        }
        return stringArg(t.text, 1024, allowEmpty);
    }
    bool expression(Token &t, unsigned depth) {
        return peek() == 0x101 && read(t.args.emplace_back(), depth + 1);
    }
    bool names(Token &t) {
        for (unsigned n = 0; n < 4096; ++n) {
            Token item;
            if (!stringArg(item.text, 1024))
                break;
            if (item.text == "SYSTEMOFDOWN")
                return n != 0;
            t.args.push_back(std::move(item));
        }
        return false;
    }
    bool read(Token &t, unsigned depth = 0) {
        if (depth > 48 || ++budget > 524288 || peek() == absent)
            return false;
        t.at = pos;
        t.op = peek();
        pos += 2;
        switch (t.op) {
        case 0x101:
            while (peek() != 0x102) {
                if (t.args.size() >= 1024 || !read(t.args.emplace_back(), depth + 1))
                    return false;
                auto op = t.args.back().op;
                if (op >= 0x300 && op < 0x1000)
                    return false;
            }
            pos += 2;
            return !t.args.empty();
        case 0x110:
            return depth && integer(t.number);
        case 0x120:
            return name(t.text);
        case 0x130:
            return depth && stringArg(t.text, 28, true) && (t.text.empty() || t.text[0] == '$');
        case 0x410:
            return stringArg(t.text, 28) && t.text[0] == '$';
        case 0x301:
            return stringArg(t.text);
        case 0x303:
            if (pos >= limit)
                return false;
            t.number = code[pos++];
            return true;
        case 0x481:
        case 0x491:
            if (!stringArg(t.text, 1024, t.op == 0x491))
                return false;
            for (unsigned n = 0; n < (t.op == 0x481 ? 1u : 5u); ++n)
                if (!expression(t, depth))
                    return false;
            return address(t);
        case 0x4e1:
            if (!integer(t.number))
                return false;
            [[fallthrough]];
        case 0x480:
        case 0x490:
        case 0x4e0:
        case 0x4e2:
        case 0x4fd:
        case 0x4fe:
        case 0x4ff:
        case 0x111e:
        case 0x111f:
            return address(t);
        case 0x1015:
            if (!expression(t, depth))
                return false;
            [[fallthrough]];
        case 0x2026:
        case 0x202d:
            return names(t);
        case 0x1019:
        case 0x101e:
        case 0x1024:
            // String functions use two operands. Either may be a variable.
            if (!operand(t))
                return false;
            return operand(t.args.emplace_back(), true);
        case 0x1509:
        case 0x160c:
        case 0x200f:
            return expression(t, depth) && operand(t, true);
        case 0x160d:
            for (int n = 0; n < 6; ++n)
                if (!expression(t, depth))
                    return false;
            for (int n = 0; n < 4; ++n)
                if (!stringArg(t.args.emplace_back().text, 1024, true))
                    return false;
            return true;
        case 0x1307:
        case 0x130e:
            for (unsigned n = 0; n < 4096; ++n) {
                auto &item = t.args.emplace_back();
                if (!stringArg(item.text, 1024) || !expression(item, depth))
                    return false;
                const auto &value = item.args.front().args;
                if (value.size() != 1 || value.front().op != 0x110)
                    return false;
                if (value.front().number == -9999) {
                    t.args.pop_back();
                    return true;
                }
            }
            return false;
        case 0x1403:
        case 0x1408:
            return stringArg(t.text);
        case 0x2012:
        case 0x2013:
        case 0x202e:
        case 0x202f:
        case 0x101d:
        case 0x101f:
        case 0x1007:
        case 0x1014:
        case 0x1101:
        case 0x1103:
        case 0x1105:
        case 0x1129:
        case 0x120e:
        case 0x1305:
        case 0x1308:
        case 0x130b:
        case 0x2010:
        case 0x2011:
        case 0x201c:
        case 0x201d:
        case 0x201f:
        case 0x2102:
            return operand(t, t.op == 0x1014 || t.op == 0x201c);
        case 0x1c0:
        case 0x1c1:
        case 0x1c2:
        case 0x1c3:
        case 0x1c4:
        case 0x1c7:
        case 0x1c8:
        case 0x1c9:
        case 0x1ca:
        case 0x1cb:
        case 0x1cc:
        case 0x1cd:
        case 0x1ce:
        case 0x210:
        case 0x211:
        case 0x212:
        case 0x240:
        case 0x241:
            return depth != 0;
        case 0x1f0:
        case 0x1f1:
        case 0x302:
        case 0x420:
        case 0x482:
        case 0x483:
        case 0x484:
        case 0x485:
        case 0x486:
        case 0x492:
        case 0x494:
        case 0x495:
        case 0x496:
        case 0x49a:
        case 0x49b:
        case 0x4e3:
            return !depth || t.op < 0x300;
        default:
            // Fixed-width command words. Operands follow as expression units.
            return t.op == 0x1002 || t.op == 0x1003 || (t.op >= 0x100f && t.op <= 0x1013) ||
                   t.op == 0x1016 || t.op == 0x101a || t.op == 0x101c ||
                   (t.op >= 0x1020 && t.op <= 0x1022) || t.op == 0x1104 ||
                   (t.op >= 0x1106 && t.op <= 0x110a) || t.op == 0x1115 || t.op == 0x1116 ||
                   t.op == 0x1120 || t.op == 0x1121 || (t.op >= 0x1123 && t.op <= 0x1126) ||
                   t.op == 0x1128 || (t.op >= 0x112a && t.op <= 0x112d) || t.op == 0x1201 ||
                   (t.op >= 0x1204 && t.op <= 0x1207) || (t.op >= 0x120b && t.op <= 0x120d) ||
                   (t.op >= 0x120f && t.op <= 0x1214) || t.op == 0x1216 || t.op == 0x1219 ||
                   (t.op >= 0x1301 && t.op <= 0x1304) || t.op == 0x1306 || t.op == 0x1309 ||
                   t.op == 0x130a || t.op == 0x130c || t.op == 0x130f || t.op == 0x1311 ||
                   t.op == 0x131a || t.op == 0x131b || t.op == 0x1329 || t.op == 0x132a ||
                   t.op == 0x132d || t.op == 0x1401 || t.op == 0x1402 || t.op == 0x1404 ||
                   t.op == 0x1405 || (t.op >= 0x1409 && t.op <= 0x140f) || t.op == 0x1501 ||
                   t.op == 0x1502 || (t.op >= 0x1505 && t.op <= 0x1508) || t.op == 0x150a ||
                   (t.op >= 0x1603 && t.op <= 0x160a) || (t.op >= 0x160f && t.op <= 0x1614) ||
                   (t.op >= 0x2001 && t.op <= 0x2005) || t.op == 0x2008 || t.op == 0x200a ||
                   t.op == 0x200b || t.op == 0x200c || t.op == 0x2016 || t.op == 0x2018 ||
                   t.op == 0x2019 || (t.op >= 0x2022 && t.op <= 0x2025) ||
                   (t.op >= 0x2027 && t.op <= 0x202a) || t.op == 0x202c || t.op == 0x2101;
        }
    }
};

// Normalize the nested HGO expressions to postfix instructions. Calls can
// then yield at a menu and resume with their return value still on the stack.
inline bool flattenExpression(vector<Token> &words, vector<Token> &out) {
    int operands = 0;
    for (size_t i = 0; i < words.size(); ++i) {
        Token t = std::move(words[i]);
        switch (t.op) {
        case 0x101:
            if (!flattenExpression(t.args, out))
                return false;
            ++operands;
            continue;
        case 0x110:
        case 0x120:
            ++operands;
            break;
        case 0x130:
            if (!t.text.empty()) {
                while (i + 1 < words.size() && words[i + 1].op == 0x1f0) {
                    i += 2;
                    if (i >= words.size() || words[i].op != 0x101 ||
                        !flattenExpression(words[i].args, out) || ++t.arity > 64)
                        return false;
                }
                if (++i >= words.size() || words[i].op != 0x1f1)
                    return false;
            } else {
                if (++i >= words.size() || words[i].op < 0x1000)
                    return false;
                t = std::move(words[i]);
                if (t.op == 0x1015) {
                    if (t.args.empty() || !flattenExpression(t.args[0].args, out))
                        return false;
                    t.args.erase(t.args.begin());
                    t.arity = 1;
                }
                while (i + 1 < words.size() && words[i + 1].op == 0x101) {
                    ++i;
                    if (!flattenExpression(words[i].args, out) || ++t.arity > 64)
                        return false;
                }
            }
            ++operands;
            break;
        case 0x240:
        case 0x241:
            if (!operands)
                return false;
            break;
        default:
            if (((t.op < 0x1c0 || t.op > 0x1ce) && (t.op < 0x210 || t.op > 0x212)) ||
                --operands < 1)
                return false;
        }
        out.push_back(std::move(t));
    }
    return operands == 1;
}
inline bool prepareExpression(Token &t) {
    if (t.op == 0x101) {
        vector<Token> postfix;
        if (!flattenExpression(t.args, postfix))
            return false;
        t.args = std::move(postfix);
    } else {
        for (auto &arg : t.args)
            if (!prepareExpression(arg))
                return false;
    }
    return true;
}

struct Unit {
    vector<Token> code;
    unordered_multimap<string, u32> functions;
    map<u32, u32> limits;
    unordered_map<u32, map<int32_t, u32>> switches;
    unordered_map<u32, u32> otherwise;
    u32 invalidAt = 0;
    bool chains() {
        set<u32> linked;
        for (u32 pc = 0; pc < code.size(); ++pc) {
            const auto &word = code[pc];
            invalidAt = word.at;
            if (word.op != 0x4e0 && word.op != 0x480 && word.op != 0x490)
                continue;
            u32 dest = word.target, count = 0;
            bool hasDefault = false;
            while (dest != absent && dest > pc && linked.insert(dest).second) {
                const auto &item = code[dest];
                if (item.op == word.op + (word.op == 0x4e0 ? 3 : 2)) {
                    dest = absent;
                    break;
                }
                if (item.target <= dest || item.target == absent || hasDefault)
                    return false;
                if (item.op == word.op + 1) {
                    if (word.op == 0x4e0 && !switches[pc].emplace(item.number, dest + 1).second)
                        return false;
                    if (++count > (word.op == 0x4e0 ? 4096u : 256u))
                        return false;
                } else if (word.op == 0x4e0 && item.op == 0x4e2) {
                    otherwise[pc] = dest + 1;
                    hasDefault = true;
                } else
                    return false;
                dest = item.target;
            }
            if (!count || dest != absent)
                return false;
        }
        for (u32 pc = 0; pc < code.size(); ++pc) {
            auto op = code[pc].op;
            if (((op >= 0x4e1 && op <= 0x4e3) || op == 0x481 || op == 0x482 || op == 0x491 ||
                 op == 0x492) &&
                !linked.contains(pc))
                return false;
        }
        return true;
    }
    bool parse(const Bytes &data) {
        if (!code.empty() || data.size() < 42 || data.size() > (16u << 20))
            return false;
        auto count = le(data.data());
        if (!count || count > 8192 || 4 + count * 36 >= data.size())
            return false;
        auto base = 4 + count * 36, size = u32(data.size() - base);
        Cursor r{data.data() + base, 0, size};
        for (u32 i = 0; i < count; ++i) {
            auto row = data.data() + 4 + i * 36;
            string label = lower(utf8(ocha::pack::fixedString(row, 28)));
            auto type = le(row + 28), first = le(row + 32);
            auto end = i + 1 < count ? le(row + 68) : size;
            u32 begin = u32(code.size());
            if (first != r.pos || first >= end || end > size || !type || type > 3 ||
                label.size() < 2 || label.front() != '$')
                return false;
            functions.emplace(label, begin);
            r.limit = end;
            while (r.pos < end) {
                invalidAt = r.pos;
                if (!r.read(code.emplace_back()))
                    return false;
                auto &instruction = code.back();
                if (instruction.op == 0x410 || instruction.op == 0x1101 ||
                    instruction.op == 0x1103 || instruction.op == 0x1105) {
                    while (r.peek() == 0x1f0) {
                        r.pos += 2;
                        if (instruction.args.size() >= 64 || !r.expression(instruction, 0))
                            return false;
                    }
                    if (r.peek() == 0x1f1)
                        r.pos += 2;
                    else if (!instruction.args.empty() || instruction.op != 0x410)
                        return false;
                }
                if (!prepareExpression(instruction))
                    return false;
            }
            auto last = code.back().op;
            if (last != 0x420 && last != 0x482 && last != 0x492 && last != 0x4ff)
                return false;
            limits[begin] = u32(code.size());
            // Resolve every jump in its own function. Only instruction starts
            // are valid, never the interior of a literal or expression.
            for (size_t pc = begin; pc < code.size(); ++pc) {
                auto &t = code[pc];
                if (t.target == absent)
                    continue;
                auto labelAt =
                    lower_bound(code.begin() + begin, code.end(), t.target,
                                [](const Token &a, u32 offset) { return a.at < offset; });
                if (labelAt == code.end() || labelAt->at != t.target)
                    return false;
                t.target = u32(labelAt - code.begin());
            }
        }
        return chains();
    }
};
} // namespace activesoft
