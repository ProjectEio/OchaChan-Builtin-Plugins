#pragma once
#include "pages.hpp"

namespace activesoft {
struct Context : Memory {
    Scene scene;
    ScreenState screen;
    u64 elapsed = 0;
    bool builtin(const Token &word, const vector<Value> &args, Value &out) {
        auto count = args.size();
        auto n = [&](size_t i) -> int { return args[i].number; };
        string a, b;
        if (!operand(word, a))
            return false;
        switch (word.op) {
        case 0x100f:
            out = int(screen.skip);
            return count == 0;
        case 0x1010: {
            if (count != 1)
                return false;
            // Width in the source character set, before scaling by a half cell.
            int length = 0;
            for (size_t i = 0; i < args[0].text.size();) {
                auto s = args[0].text.data() + i;
                if (u8(*s) < 128) {
                    ++length;
                    ++i;
                } else if (u8(*s) < 224) {
                    length += 2;
                    i += 2;
                } else {
                    bool half = i + 2 < args[0].text.size() && u8(s[0]) == 0xef &&
                                ((u8(s[1]) == 0xbd && u8(s[2]) >= 0xa1) ||
                                 (u8(s[1]) == 0xbe && u8(s[2]) <= 0x9f));
                    length += half ? 1 : 2;
                    i += 3;
                }
            }
            out = length;
            return true;
        }
        case 0x1011:
            if (count != 1 || n(0) <= 0)
                return false;
            randomState = randomState * 1664525u + 1013904223u;
            out = int((u64(randomState) * u32(n(0))) >> 32);
            return true;
        case 0x1012:
        case 0x1013:
            if (count != 2)
                return false;
            out = word.op == 0x1012 ? min(n(0), n(1)) : max(n(0), n(1));
            return true;
        case 0x1014:
            out = a;
            return !count;
        case 0x1015:
            if (count != 1 || size_t(n(0)) >= word.args.size())
                return false;
            out = word.args[n(0)].text;
            return true;
        case 0x1016:
            if (count != 1)
                return false;
            out = args[0].str();
            return true;
        case 0x1019:
        case 0x101e:
        case 0x1024:
            if (count || word.args.size() != 1 || !operand(word.args[0], b))
                return false;
            if (word.op == 0x1019) {
                if (a.size() + b.size() > 16384)
                    return false;
                out = a + b;
            } else {
                if (word.op == 0x1024) {
                    a = lower(a);
                    b = lower(b);
                }
                out = a < b ? -1 : int(a != b);
            }
            return true;
        case 0x101a:
            if (count < 2 || size_t(n(0)) >= count - 1)
                return false;
            out = args[1 + n(0)];
            return true;
        case 0x101c:
            if (count != 1 || n(0) == INT32_MIN)
                return false;
            out = abs(n(0));
            return true;
        case 0x101d: {
            if (count != 2 || n(0) < 0 || n(1) < 0)
                return false;
            auto next = [&](size_t pos, int step) {
                while (step-- > 0 && pos < a.size()) {
                    ++pos;
                    while (pos < a.size() && (u8(a[pos]) & 192) == 128)
                        ++pos;
                }
                return pos;
            };
            auto start = next(0, n(0));
            out = a.substr(start, next(start, n(1)) - start);
            return true;
        }
        case 0x101f: {
            auto key = resourceName(a);
            out = int(program->files.contains(key + ".edt") ||
                      program->files.contains(key + ".ed8") || program->files.contains(key));
            return !count;
        }
        case 0x110a:
            out = int(screen.skip);
            return !count;
        case 0x1120:
            out = int(screen.saveEnabled);
            return !count;
        case 0x1506:
        case 0x1507: {
            if (count != 1)
                return false;
            auto image = screen.pages.find(n(0));
            if (!image)
                return false;
            out = int(word.op == 0x1506 ? image->w : image->h);
            return true;
        }
        case 0x1508:
            out = screen.pages.firstFree();
            return !count && out.number >= 0;
        case 0x150a:
            if (count != 1)
                return false;
            out = int(screen.pages.find(n(0)) != nullptr);
            return true;
        case 0x1605: {
            if (count)
                return false;
            int free = 1;
            while (screen.objects.contains(free))
                ++free;
            out = free;
            return true;
        }
        case 0x160f:
        case 0x1610:
        case 0x1613: {
            if (count != 1)
                return false;
            auto obj = screen.objects.find(n(0));
            if (word.op == 0x1613) {
                out = int(obj != screen.objects.end());
                return true;
            }
            if (obj == screen.objects.end())
                return false;
            out = word.op == 0x160f ? obj->second.x : obj->second.y;
            return true;
        }
        case 0x2001:
            if (count != 3 || u32(n(0)) > 255 || u32(n(1)) > 255 || u32(n(2)) > 255)
                return false;
            out = n(0) | (n(1) << 8) | (n(2) << 16);
            return true;
        case 0x2010:
        case 0x2011: {
            if (count || !program->graphic(a))
                return reject(program->failure);
            auto size = program->pictures.at(a);
            out = int(word.op == 0x2010 ? size.first : size.second);
            return true;
        }
        case 0x2012: {
            if (count)
                return false;
            if (!program->graphic(a))
                return reject(program->failure);
            out = int(screen.pages.files.contains(12) && screen.pages.files.at(12) == a);
            return true;
        }
        case 0x2013:
            if (count || !program->graphic(a))
                return reject(program->failure);
            out = int(a.ends_with(".edt"));
            return true;
        case 0x2101:
            out = int32_t(u32(elapsed));
            return count == 0;
        default:
            return reject("尚未实现的 HGO 内置函数 " + to_string(word.op));
        }
    }
    bool eval(const Token &e, Value &v, bool suspend = false) {
        return evaluate(
            e, v, [&](const auto &t, const auto &a, auto &out) { return builtin(t, a, out); },
            suspend);
    }
    bool values(const vector<Token> &args, vector<Value> &out) {
        for (const auto &t : args)
            if (!eval(t, out.emplace_back()))
                return false;
        return true;
    }
};
} // namespace activesoft
