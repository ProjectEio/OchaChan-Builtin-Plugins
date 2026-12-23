#pragma once
#include "runtime/scene_state.hpp"
#include <bit>
#include <variant>

namespace ism {
using namespace ocha::playback;

// ISM SCRIPT code offsets are relative to the code stream. JMP and JZ are
// relative to the opcode, not the next instruction. See regomne/chinesize,
// ISM/rslt/{ism,inst}.txt and ISM/ScriptParser/ScriptParser/sparser.cpp.
struct Program : Resources {
    struct Op {
        u8 kind;
        u32 arg = 0;
        double number = 0;
        string literal;
    };
    struct Branch {
        u32 otherwise;
        unordered_map<u32, u32> targets;
    };
    vector<Branch> branches;
    vector<Op> ops;
    u32 entry = 0;
    u32 globals = 0;
    static bool literal(const u8 *code, u32 size, u32 &p, string &raw) {
        if (p >= size)
            return false;
        u32 len = code[p++];
        if (len == 255) {
            if (size - p < 4)
                return false;
            len = le(code + p);
            p += 4;
        }
        if (len > size - p || len > 16384)
            return false;
        raw.reserve(len);
        for (u32 j = 0; j < len; ++j) {
            auto c = u8(~code[p++]);
            if (!c && j + 1 == len)
                break;
            if (!c)
                return false;
            raw.push_back(char(c));
        }
        return true;
    }
    bool parse(const Bytes &b) {
        if (b.size() < 44 || b.size() > 16u << 20 || memcmp(b.data(), "ISM SCRIPT\0\0", 12) ||
            le(b.data() + 12) != b.size())
            return false;
        const u32 start = le(b.data() + 16), count = le(b.data() + 28);
        globals = le(b.data() + 20);
        if (!count || count != le(b.data() + 24) || count > 65536 || globals > 65536 ||
            start < 32 + count * 12 || start >= b.size())
            return false;
        const auto *code = b.data() + start;
        const auto size = u32(b.size() - start);
        u32 end = 0;
        vector<u32> symbols;
        for (u32 i = 0; i < count; i++) {
            u32 offset = le(b.data() + 32 + 12 * i);
            if (offset < end || offset > size || size - offset < 5 || code[offset] != 0x24)
                return false;
            u32 length = le(code + offset + 1);
            if (length < 5 || length > size - offset)
                return false;
            end = offset + length;
        }
        // Export names are preceded by 12 bytes of metadata. Imports contain
        // only the length-prefixed, NUL-terminated name.
        u32 cursor = 32 + count * 12;
        for (int table = 0; table < 2; table++) {
            if (start - cursor < 12)
                return false;
            u32 total = le(b.data() + cursor);
            if (total > 65536 ||
                u64(le(b.data() + cursor + 4)) + le(b.data() + cursor + 8) != total)
                return false;
            cursor += 12;
            for (u32 i = 0; i < total; i++) {
                if (!table) {
                    if (start - cursor < 12)
                        return false;
                    auto offset = le(b.data() + cursor);
                    if (offset & 0x80000000u) {
                        if ((offset & 0x7fffffffu) >= globals)
                            return false;
                    } else
                        symbols.push_back(offset);
                    cursor += 12;
                }
                if (cursor >= start)
                    return false;
                auto len = b[cursor++];
                if (len >= start - cursor || b[cursor + len])
                    return false;
                cursor += len + 1;
            }
        }
        if (cursor != start)
            return false;
        unordered_map<u32, u32> address;
        u32 p = 0;
        size_t totalStringBytes = 0;
        u32 cases = 0;
        while (p < end) {
            if (ops.size() >= 262144)
                return false;
            const u32 index = p;
            address.emplace(index, u32(ops.size()));
            auto &op = ops.emplace_back();
            op.kind = code[p++];
            switch (op.kind) {
            case 0x05:
            case 0x06:
            case 0x0b:
            case 0x0c:
            case 0x0d:
            case 0x0e:
            case 0x10:
            case 0x11:
            case 0x12:
            case 0x13:
            case 0x14:
            case 0x15:
            case 0x16:
            case 0x17:
            case 0x18:
            case 0x19:
            case 0x1a:
            case 0x1b:
            case 0x1c:
            case 0x1d:
            case 0x1e:
            case 0x1f:
            case 0x2f:
            case 0x35:
            case 0x36:
            case 0x37:
            case 0x40:
            case 0x41:
            case 0x42:
            case 0x43:
            case 0x50:
            case 0x80:
            case 0xb0:
            case 0xd0:
            case 0xfa:
            case 0xfb:
            case 0xfe:
                break;
            case 0x0f: {
                // ISM Engine/collection/tools/vm_analysis.md, section 7. Relative
                // destinations in both table types use the SWITCH opcode as base.
                if (end - p < 8)
                    return false;
                u32 offset = le(code + p), n = le(code + p + 4);
                p += 8;
                if (offset < end || offset > size || size - offset < 8 || !n || n > 262144 - cases)
                    return false;
                cases += n;
                const auto *table = code + offset;
                u32 marker = le(table);
                bool range = marker == 0xff000000;
                if ((!range && marker != 0xfe000000) ||
                    (range ? 12 + n * 4 : n * 8) > size - offset)
                    return false;
                op.arg = u32(branches.size());
                auto &branch = branches.emplace_back();
                branch.otherwise = index + le(table + 4);
                u32 low = range ? le(table + 8) : 0;
                if (range && low > UINT32_MAX - (n - 1))
                    return false;
                for (u32 j = range ? 0 : 1; j < n; ++j) {
                    u32 key = range ? low + j : le(table + 8 * j);
                    auto dest = index + le(table + (range ? 12 + j * 4 : 4 + j * 8));
                    if (!branch.targets.emplace(key, dest).second)
                        return false;
                }
                break;
            }
            case 0x20:
            case 0x21:
            case 0x24:
            case 0x30:
            case 0x38:
            case 0x3a:
            case 0x3e:
            case 0x45: {
                if (end - p < 4)
                    return false;
                op.arg = le(code + p);
                p += 4;
                if (op.kind == 0x45) {
                    u32 pos = op.arg;
                    if (pos >= size || code[pos++] != 0x33 || !literal(code, size, pos, op.literal))
                        return false;
                } else if (op.kind == 0x20 || op.kind == 0x21 || op.kind == 0x24) {
                    auto target = int64_t(index) + int32_t(op.arg);
                    if (target < 0 || target > end)
                        return false;
                    op.arg = u32(target);
                }
                break;
            }
            case 0x32:
                if (end - p < 8)
                    return false;
                op.number = bit_cast<double>(u64(le(code + p)) | (u64(le(code + p + 4)) << 32));
                p += 8;
                if (!isfinite(op.number))
                    return false;
                break;
            case 0x33:
                if (!literal(code, end, p, op.literal))
                    return false;
                break;
            default:
                return false;
            }
            totalStringBytes += op.literal.size();
            if (totalStringBytes > 16u << 20)
                return false;
        }
        for (auto symbol : symbols)
            if (!address.contains(symbol))
                return false;
        // Enter the initial function after its five-byte prologue. When reached
        // by normal control flow, the prologue is a JMP past the function body.
        if (le(b.data() + 32) == 0) {
            if (!address.contains(5))
                return false;
            entry = address.at(5);
        }
        for (auto &branch : branches) {
            if (!address.contains(branch.otherwise))
                return false;
            branch.otherwise = address.at(branch.otherwise);
            for (auto &[key, dest] : branch.targets) {
                if (!address.contains(dest))
                    return false;
                dest = address.at(dest);
            }
        }
        address.emplace(end, u32(ops.size()));
        for (u32 i = 0; i < count; i++)
            if (!address.contains(le(b.data() + 32 + 12 * i)))
                return false;
        for (auto &op : ops) {
            if (op.kind == 0x20 || op.kind == 0x21 || op.kind == 0x24) {
                auto dest = address.find(op.arg);
                if (dest == address.end())
                    return false;
                op.arg = dest->second;
            } else if (op.kind == 0x45 && op.arg < end &&
                       (!address.contains(op.arg) || ops[address.at(op.arg)].kind != 0x33))
                return false;
        }
        fingerprint = ocha::runtime::fnv1a(b.data(), u32(b.size()));
        return !ops.empty();
    }
};

struct Player {
    static constexpr int width = 1280, height = 720;
    using Value = variant<int32_t, string, double>;
    const Program *source = nullptr;
    vector<Value> vars, stack;
    Scene scene;
    Bookmark mark;
    vector<Choice> choices;
    string text;
    bool ended = false;
    size_t copied = 0;
    u32 pc = 0, cycles = 0;
    bool charge(const Value &v) {
        if (auto s = get_if<string>(&v))
            copied += s->size();
        return copied <= (32u << 20);
    }
    static double numeric(const Value &v) {
        return v.index() == 0 ? double(get<int32_t>(v)) : get<double>(v);
    }
    bool binary(u8 op) {
        if (stack.size() < 2)
            return false;
        Value rhs = std::move(stack.back());
        stack.pop_back();
        auto &lhs = stack.back();
        if (op == 0x10) {
            auto i = get_if<int32_t>(&lhs);
            if (!i || u32(*i) >= vars.size() || !charge(rhs))
                return false;
            vars[*i] = rhs;
            lhs = std::move(rhs);
            return true;
        }
        if (lhs.index() == 1 || rhs.index() == 1) {
            if (lhs.index() != 1 || rhs.index() != 1)
                return false;
            if (op == 0x11) {
                auto &s = get<string>(lhs);
                auto &t = get<string>(rhs);
                if (s.size() + t.size() > 16384 || !charge(rhs))
                    return false;
                s += t;
            } else if (op == 0x16 || op == 0x19)
                lhs = int32_t((lhs == rhs) == (op == 0x16));
            else
                return false;
            return true;
        }
        if (lhs.index() == 2 || rhs.index() == 2) {
            double a = numeric(lhs), b = numeric(rhs);
            switch (op) {
            case 0x11:
                lhs = a + b;
                break;
            case 0x12:
                lhs = a - b;
                break;
            case 0x13:
                lhs = a * b;
                break;
            case 0x14:
                if (!b)
                    return false;
                lhs = a / b;
                break;
            case 0x16:
                lhs = int32_t(a == b);
                break;
            case 0x17:
                lhs = int32_t(a > b);
                break;
            case 0x18:
                lhs = int32_t(a < b);
                break;
            case 0x19:
                lhs = int32_t(a != b);
                break;
            case 0x1a:
                lhs = int32_t(a >= b);
                break;
            case 0x1b:
                lhs = int32_t(a <= b);
                break;
            default:
                return false;
            }
            return isfinite(numeric(lhs));
        }
        int32_t a = get<int32_t>(lhs), b = get<int32_t>(rhs);
        switch (op) {
        case 0x0b:
            if (b < 0 || b >= 32)
                return false;
            lhs = int32_t(u32(a) << b);
            break;
        case 0x0c:
            lhs = int32_t(a && b);
            break;
        case 0x0d:
            lhs = int32_t(a || b);
            break;
        case 0x0e:
            lhs = a ^ b;
            break;
        case 0x11:
            lhs = int32_t(u32(a) + u32(b));
            break;
        case 0x12:
            lhs = int32_t(u32(a) - u32(b));
            break;
        case 0x13:
            lhs = int32_t(u32(a) * u32(b));
            break;
        case 0x14:
        case 0x15:
            if (!b || (a == INT32_MIN && b == -1))
                return false;
            lhs = op == 0x14 ? a / b : a % b;
            break;
        case 0x16:
            lhs = int32_t(a == b);
            break;
        case 0x17:
            lhs = int32_t(a > b);
            break;
        case 0x18:
            lhs = int32_t(a < b);
            break;
        case 0x19:
            lhs = int32_t(a != b);
            break;
        case 0x1a:
            lhs = int32_t(a >= b);
            break;
        case 0x1b:
            lhs = int32_t(a <= b);
            break;
        case 0x1c:
            lhs = a & b;
            break;
        case 0x1d:
            lhs = a | b;
            break;
        default:
            return false;
        }
        return true;
    }
    bool step(int selected = -1) {
        if (ended || !source || selected != -1 || mark.page >= 65536)
            return false;
        string line;
        while (pc < source->ops.size()) {
            if (++cycles > 1000000 || stack.size() > 1024)
                return false;
            const auto &op = source->ops[pc++];
            const auto k = op.kind;
            if ((k >= 0x0b && k <= 0x0e) || (k >= 0x10 && k <= 0x1d)) {
                if (!binary(k))
                    return false;
                continue;
            }
            switch (k) {
            case 0x05:
            case 0x06:
                if (stack.empty())
                    return false;
                stack.pop_back();
                break;
            case 0x1e:
            case 0x1f:
            case 0x21:
            case 0x37: {
                if (stack.empty() || stack.back().index() != 0)
                    return false;
                auto v = get<int32_t>(stack.back());
                if (k == 0x21) {
                    if (!v)
                        pc = op.arg;
                    stack.pop_back();
                } else if (k == 0x37) {
                    if (u32(v) >= vars.size() || !charge(vars[v]))
                        return false;
                    stack.back() = vars[v];
                } else
                    stack.back() = k == 0x1e ? int32_t(!v) : int32_t(0u - u32(v));
                break;
            }
            case 0x0f: {
                if (stack.empty() || stack.back().index() != 0)
                    return false;
                auto key = u32(get<int32_t>(stack.back()));
                stack.pop_back();
                const auto &branch = source->branches[op.arg];
                auto dest = branch.targets.find(key);
                pc = dest == branch.targets.end() ? branch.otherwise : dest->second;
                break;
            }
            case 0x20:
            case 0x24:
                pc = op.arg;
                break;
            case 0x35:
            case 0x36:
            case 0xfb:
            case 0xfe:
                break;
            case 0x2f:
                ended = line.empty();
                return false;
            case 0x30:
            case 0x3a:
            case 0x3e:
                stack.emplace_back(int32_t(op.arg));
                break;
            case 0x32:
                stack.emplace_back(op.number);
                break;
            case 0x33:
            case 0x45:
                if ((copied += op.literal.size()) > 32u << 20)
                    return false;
                stack.emplace_back(op.literal);
                break;
            case 0x38:
                if (op.arg >= vars.size() || !charge(vars[op.arg]))
                    return false;
                stack.push_back(vars[op.arg]);
                break;
            case 0x40:
            case 0x41:
            case 0x42:
                if (stack.empty())
                    return false;
                stack.back() = int32_t(stack.back().index() == unsigned(k - 0x40));
                break;
            case 0x43:
                if (stack.empty() || stack.back().index() != 1)
                    return false;
                stack.back() = int32_t(get<string>(stack.back()).size());
                break;
            case 0x50:
                if (stack.empty())
                    return false;
                break;
            case 0xfa:
                if (stack.empty() || !charge(stack.back()))
                    return false;
                stack.push_back(stack.back());
                break;
            case 0xb0:
            case 0x80:
            case 0xd0:
                if (!stack.empty() && stack.back().index() == 1) {
                    line += get<string>(stack.back());
                    stack.pop_back();
                } else if (k == 0xb0 && !stack.empty() && stack.back().index() == 0) {
                    auto ch = get<int32_t>(stack.back());
                    if (ch <= 0 || ch > 65535)
                        return false;
                    if (ch > 255)
                        line += char(ch >> 8);
                    line += char(ch);
                    stack.pop_back();
                } else if (k == 0xb0)
                    return false;
                if (line.size() > 8192)
                    return false;
                if (k != 0xb0) {
                    if (line.empty())
                        return false;
                    text = utf8(line);
                    ++mark.page;
                    return true;
                }
                break;
            default:
                return false;
            }
        }
        return false;
    }
    bool restore(const Program &p, const string &, const Bookmark &m) {
        if (!m.page || m.page > 65536 || m.count)
            return false;
        source = &p;
        pc = p.entry;
        vars.resize(p.globals);
        for (u32 i = 0; i < m.page; i++)
            if (!step())
                return false;
        return true;
    }
    static bool validate(const Program &p) {
        Player v;
        if (!v.restore(p, {}, Bookmark{1}))
            return false;
        while (v.step()) {
        }
        return v.ended;
    }
};
} // namespace ism
