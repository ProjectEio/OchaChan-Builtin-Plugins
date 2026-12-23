#pragma once
#include "snx.hpp"

namespace supernekox {
struct Frame {
    const Module *module = nullptr;
    size_t pc = 0;
    array<int, 16> params{};
    map<int, int> locals;
    vector<size_t> returns;
    explicit Frame(const Module &m) : module(&m), pc(m.first) {}
};

struct State {
    map<int, int> flags, global;
    map<int, string> strings;
    map<int, Program::Key> bindings;
    map<int, u32> palette;
    vector<Frame> frames;
    size_t storage = 0;

    bool putString(int id, string value) {
        if (id < 0 || id >= 65536 || value.size() > 8192 || storage + value.size() > (512u << 10))
            return false;
        auto &dst = strings[id];
        storage = storage - dst.size() + value.size();
        dst = std::move(value);
        return true;
    }

    // SNX postfix expressions carry a reference until an arithmetic operator
    // turns it into a value. A write is legal only in a statement expression.
    bool expr(Cursor &in, int &result, bool statement = false) {
        struct Cell {
            int value;
            int *ref = nullptr;
        };
        array<Cell, 64> stack;
        size_t size = 0;
        bool assigned = false;
        for (unsigned steps = 0; steps < 512 && in.valid; ++steps) {
            auto code = in.byte();
            if (code == 0x7f) {
                if (size != 1 || assigned != statement || !in.valid)
                    return false;
                result = stack[0].value;
                return true;
            }
            if (assigned)
                return false;
            if (code == 0 || code == 2 || code == 3) {
                if (size == stack.size())
                    return false;
                u32 v = code == 0 ? in.byte() : in.word();
                if (code == 3)
                    v |= in.word() << 16;
                stack[size++] = {int32_t(v)};
                continue;
            }
            if (!size)
                return false;
            if (code == 0x12 || code == 0x13 || code == 0x1a || code == 0x1b) {
                int id = stack[size - 1].value;
                if (id < 0 || id > 65535)
                    return false;
                auto &frame = frames.back();
                int *ref = nullptr;
                if (code == 0x1a) {
                    if (size_t(id) >= frame.params.size())
                        return false;
                    ref = &frame.params[id];
                } else {
                    auto &data = code == 0x12 ? flags : code == 0x13 ? global : frame.locals;
                    if (data.size() >= 8192 && !data.contains(id))
                        return false;
                    ref = &data[id];
                }
                stack[size - 1] = {*ref, ref};
                continue;
            }
            if (code == 0x30) {
                if (stack[size - 1].value == INT32_MIN)
                    return false;
                stack[size - 1] = {-stack[size - 1].value};
                continue;
            }
            if (code == 0x40 || code == 0x41) {
                auto &cell = stack[size - 1];
                int delta = code == 0x40 ? 1 : -1;
                if (!statement || !cell.ref ||
                    (delta > 0 ? cell.value == INT32_MAX : cell.value == INT32_MIN))
                    return false;
                *cell.ref += delta;
                cell.value = *cell.ref;
                assigned = true;
                continue;
            }
            if (size < 2)
                return false;
            int64_t b = stack[--size].value, a = stack[size - 1].value, v = 0;
            switch (code) {
            case 0x50:
                v = a * b;
                break;
            case 0x51:
                if (!b)
                    return false;
                v = a / b;
                break;
            case 0x52:
                if (!b)
                    return false;
                v = a % b;
                break;
            case 0x53:
                v = a + b;
                break;
            case 0x54:
                v = a - b;
                break;
            case 0x55:
                v = a > b;
                break;
            case 0x56:
                v = a < b;
                break;
            case 0x57:
                v = a >= b;
                break;
            case 0x58:
                v = a <= b;
                break;
            case 0x59:
                v = a == b;
                break;
            case 0x5a:
                v = a != b;
                break;
            case 0x5b:
                v = a & b;
                break;
            case 0x5c:
                v = a | b;
                break;
            case 0x5e:
                v = a && b;
                break;
            case 0x5f:
                v = a || b;
                break;
            case 0x70:
                if (!statement || !stack[size - 1].ref)
                    return false;
                v = b;
                *stack[size - 1].ref = int(v);
                assigned = true;
                break;
            default:
                return false;
            }
            if (v < INT32_MIN || v > INT32_MAX)
                return false;
            stack[size - 1] = {int(v)};
        }
        return false;
    }
    static bool decimal(string_view text, int &id) {
        if (text.empty() || text.size() > 5)
            return false;
        id = 0;
        for (char c : text) {
            if (c < '0' || c > '9')
                return false;
            id = id * 10 + c - '0';
        }
        return id < 65536;
    }
    bool literal(Cursor &in, string &out) {
        unsigned id = in.word();
        if (!in.valid)
            return false;
        if (id == 0xffff) {
            int key;
            if (!expr(in, key) || !strings.contains(key))
                return false;
            out = strings.at(key);
        } else {
            auto it = in.module.strings.find(id);
            if (it == in.module.strings.end())
                return false;
            out = it->second;
        }
        return true;
    }
    // Expand only the two typed SNX substitutions. Formatting
    // never passes a script-supplied format to the C variadic printf family.
    bool format(string_view s, string &out, bool display, int depth = 0) const {
        if (depth > 6)
            return false;
        while (!s.empty()) {
            if (out.size() >= 8192)
                return false;
            if (s.front() != '@') {
                out.push_back(s.front());
                s.remove_prefix(1);
                continue;
            }
            s.remove_prefix(1);
            if (s.empty())
                return false;
            if (s.front() != '%') {
                if (!display) {
                    out += '@';
                    out += s[0];
                    s.remove_prefix(1);
                    continue;
                }
                if (s.starts_with('n')) {
                    if (!out.empty())
                        out += '\n';
                    s.remove_prefix(1);
                } else if (s.starts_with("L15"))
                    s.remove_prefix(3);
                else if (s.front() == 'B' || s.front() == 'I') {
                    if (!Typeset::control(s, out))
                        return false;
                } else if (s.front() == '@') {
                    out += '@';
                    s.remove_prefix(1);
                } else
                    return false;
                continue;
            }
            size_t end = s.find('@', 1);
            if (end == string_view::npos || end < 7 || end > 32)
                return false;
            auto token = s.substr(0, end);
            char quote = token[1];
            if (quote != '"' && quote != '`')
                return false;
            auto close = token.find(quote, 2);
            if (close == string_view::npos || close + 3 >= token.size() ||
                (token[close + 1] != ',' && token[close + 1] != ';'))
                return false;
            string_view type = token.substr(2, close - 2);
            int key;
            if (!decimal(token.substr(close + 3), key))
                return false;
            if (token[close + 2] == 's' && type == "%s") {
                auto it = strings.find(key);
                if (it == strings.end() || !format(it->second, out, display, depth + 1))
                    return false;
            } else if (token[close + 2] == 'q' &&
                       (type == "%d" || (type.size() == 4 && type.starts_with("%0") &&
                                         type[2] >= '1' && type[2] <= '9' && type[3] == 'd'))) {
                auto &q = frames.back().locals;
                auto it = q.find(key);
                string value = to_string(it == q.end() ? 0 : it->second);
                if (type.size() == 4 && value.size() < size_t(type[2] - '0'))
                    value.insert(value.front() == '-' ? 1 : 0, size_t(type[2] - '0') - value.size(),
                                 '0');
                out += value;
            } else
                return false;
            s.remove_prefix(end + 1);
        }
        return out.size() <= 8192;
    }
};
} // namespace supernekox
