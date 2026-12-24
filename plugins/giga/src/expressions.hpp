#pragma once
#include "instructions.hpp"
#include <bit>
#include <limits>

namespace giga {
using Int = int64_t;
struct Values {
    map<string, Int> data;
    struct Member {
        int level = 1;
        bool enabled = true;
        string skill;
    };
    map<string, Member> members, fixedMembers;
    map<string, int> states;
    map<string, bool> visible, allowed, stageEnabled, buttons, enabled;
    map<int, int> options;
    Int money = 0;
    int shop = 0;
    Int dialog = 0, pick = 0;
    u64 random = 0;
    static bool binary(u32 op, Int a, Int b, Int &result) {
        switch (op) {
        case 42:
            result = a == b;
            break;
        case 43:
            result = a != b;
            break;
        case 44:
            result = a > b;
            break;
        case 45:
            result = a >= b;
            break;
        case 46:
            result = a < b;
            break;
        case 47:
            result = a <= b;
            break;
        case 48:
            return !__builtin_add_overflow(a, b, &result);
        case 50:
            return !__builtin_sub_overflow(a, b, &result);
        case 51:
            return !__builtin_mul_overflow(a, b, &result);
        case 52:
        case 53:
            if (!b || (a == INT64_MIN && b == -1))
                return false;
            result = op == 52 ? a / b : a % b;
            break;
        case 56:
            result = a & b;
            break;
        case 57:
            result = a | b;
            break;
        case 58:
            result = a ^ b;
            break;
        case 60:
        case 61:
            if (b < 0 || b >= 64)
                return false;
            result = op == 60 ? bit_cast<Int>(u64(a) << b) : (a >> b);
            break;
        case 63:
            result = a && b;
            break;
        case 64:
            result = a || b;
            break;
        default:
            return false;
        }
        return true;
    }
    static int precedence(u32 op) {
        switch (op) {
        case 63:
            return 2;
        case 64:
            return 1;
        case 56:
            return 5;
        case 57:
            return 3;
        case 58:
            return 4;
        case 42:
        case 43:
            return 6;
        case 44:
        case 45:
        case 46:
        case 47:
            return 7;
        case 60:
        case 61:
            return 8;
        case 48:
        case 50:
            return 9;
        case 51:
        case 52:
        case 53:
            return 10;
        default:
            return 0;
        }
    }
    bool builtin(const string &fn, const vector<Int> &params, Int &result, bool run) {
        if (params.empty()) {
            if (fn == "getreplaymode")
                result = 0;
            else if (fn == "getlastselect")
                result = pick;
            else if (fn == "getdialogresult")
                result = dialog;
            else
                return false;
            return true;
        }
        if (params.size() == 1) {
            auto v = params.front();
            if (fn == "sgn")
                result = (v > 0) - (v < 0);
            else if (fn == "abs") {
                if (v == INT64_MIN)
                    return false;
                result = v < 0 ? -v : v;
            } else
                return false;
            return true;
        }
        if (params.size() != 2)
            return false;
        Int a = params[0], b = params[1];
        if (fn == "max")
            result = max(a, b);
        else if (fn == "min")
            result = min(a, b);
        else if (fn == "rand") {
            if (!run) {
                result = 0;
                return true;
            }
            if (a > b || u64(b) - u64(a) > UINT32_MAX)
                return false;
            // The stream state is part of the logical replay, including conditional calls.
            random = random * 6364136223846793005ull + 1442695040888963407ull;
            result = a + Int((random >> 32) % (u64(b) - u64(a) + 1));
        } else
            return false;
        return true;
    }
    bool expression(const Code &code, View tokens, size_t &pos, Int &x, int minimum, int depth,
                    bool run) {
        if (depth > 48 || pos >= tokens.size())
            return false;
        auto &v = tokens[pos++];
        x = 0;
        if (v.kind == Integer && v.flags <= 1) {
            x = bit_cast<Int>(v.bits);
        } else if (v.isName()) {
            auto it = data.find(v.spelling);
            if (it == data.end())
                return false;
            x = it->second;
        } else if (v.punct(Left)) {
            if (!expression(code, tokens, pos, x, 1, depth + 1, run) || pos >= tokens.size() ||
                !tokens[pos++].punct(Right))
                return false;
        } else if (v.kind == Call) {
            auto name = code.function(v);
            if (name.empty() || pos >= tokens.size() || !tokens[pos++].punct(Left))
                return false;
            vector<Int> args;
            if (name == "egs_getstageobjectstate" || name == "egs_getstageobjectvisible") {
                if (pos + 1 >= tokens.size() || !tokens[pos].isString() ||
                    !tokens[pos + 1].punct(Right))
                    return false;
                const auto &key = tokens[pos].spelling;
                pos += 2;
                if (run && name == "egs_getstageobjectstate") {
                    if (!states.contains(key))
                        return false;
                    x = states.at(key);
                } else if (run) {
                    if (!visible.contains(key))
                        return false;
                    x = visible.at(key);
                }
            } else {
                if (pos < tokens.size() && !tokens[pos].punct(Right)) {
                    while (true) {
                        Int val;
                        if (args.size() >= 8 ||
                            !expression(code, tokens, pos, val, 1, depth + 1, run))
                            return false;
                        args.push_back(val);
                        if (pos == tokens.size() || !tokens[pos].punct(Comma))
                            break;
                        ++pos;
                    }
                }
                if (pos == tokens.size() || !tokens[pos++].punct(Right) ||
                    !builtin(name, args, x, run))
                    return false;
            }
        } else if (!v.flags && (v.kind == 54 || v.kind == 55 || v.kind == 59 || v.kind == 62)) {
            if (!expression(code, tokens, pos, x, 11, depth + 1, run))
                return false;
            if (v.kind == 55) {
                if (x == INT64_MIN)
                    return false;
                x = -x;
            }
            if (v.kind == 59)
                x = ~x;
            if (v.kind == 62)
                x = !x;
        } else
            return false;
        while (pos < tokens.size()) {
            auto &op = tokens[pos];
            int order = op.flags ? 0 : precedence(op.kind);
            if (order < minimum)
                break;
            ++pos;
            bool evaluate = run && !(op.kind == 63 && !x) && !(op.kind == 64 && x);
            Int y;
            if (!expression(code, tokens, pos, y, order + 1, depth + 1, evaluate))
                return false;
            if (evaluate) {
                if (!binary(op.kind, x, y, x))
                    return false;
            } else if (op.kind == 64)
                x = 1;
        }
        return true;
    }
    bool value(const Code &code, View tokens, Int &result) {
        size_t at = 0;
        return expression(code, tokens, at, result, 1, 0, true) && at == tokens.size();
    }
    bool assign(const Code &code, View row) {
        if (!row.empty() && row.back().punct(Semicolon))
            row = row.first(row.size() - 1);
        row = row.subspan(commandIndex(row));
        if (row.size() < 3 || !row[0].isName() || row[1].flags)
            return false;
        auto it = data.find(row[0].spelling);
        if (it == data.end())
            return false;
        Int y;
        if (!value(code, row.subspan(2), y))
            return false;
        auto kind = row[1].kind;
        if (kind == 69) {
            it->second = y;
            return true;
        }
        static constexpr u32 compound[]{48, 0, 50, 51, 52, 53, 56, 57, 58};
        return kind >= 70 && kind < 70 + size(compound) &&
               binary(compound[kind - 70], it->second, y, it->second);
    }
};
} // namespace giga
