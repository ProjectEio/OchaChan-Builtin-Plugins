#pragma once
#include "runtime/scene_state.hpp"
#include <bit>
#include <variant>

namespace ism {
using namespace ocha::playback;

// ISM SCRIPT code offsets are relative to the code stream. JMP and JZ are
// relative to the opcode, not the next instruction. See regomne/chinesize,
// ISM/rslt/{ism,inst}.txt and ISM/ScriptParser/ScriptParser/sparser.cpp.
struct Module {
    struct Function {
        u32 offset = 0, locals = 0, args = 0, first = 0, end = 0;
    };
    static constexpr u32 none = UINT32_MAX;
    vector<Function> functions;
    vector<string> imports;
    map<string, u32> exports;
    map<string, u32> exportedVars;
    string name;
    u32 boot = none;
    struct Op {
        u8 kind = 0, dimensions = 0;
        u32 offset = 0;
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
            // Length-delimited operands can be binary animation descriptors.
            // Embedded zeroes are valid here, never in a resource path.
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
        map<u32, u32> ids;
        for (u32 i = 0; i < count; i++) {
            u32 offset = le(b.data() + 32 + 12 * i);
            if (offset < end || offset > size || size - offset < 5 || code[offset] != 0x24)
                return false;
            u32 length = le(code + offset + 1);
            if (length < 5 || length > size - offset)
                return false;
            auto desc = b.data() + 32 + 12 * i;
            auto locals = le(desc + 4), arity = le(desc + 8);
            if (locals > 65536 || arity > 4096 || !ids.emplace(offset, i).second)
                return false;
            functions.push_back({offset, locals, arity});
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
                u32 offset = 0, a = 0, bits = 0;
                if (!table) {
                    if (start - cursor < 12)
                        return false;
                    offset = le(b.data() + cursor);
                    a = le(b.data() + cursor + 4);
                    bits = le(b.data() + cursor + 8);
                    if (offset & 0x80000000u) {
                        if ((offset & 0x7fffffffu) >= globals)
                            return false;
                    } else if (!ids.contains(offset) || functions[ids.at(offset)].locals != a ||
                               functions[ids.at(offset)].args != bits)
                        return false;
                    cursor += 12;
                }
                if (cursor >= start)
                    return false;
                auto len = b[cursor++];
                if (len >= start - cursor || b[cursor + len])
                    return false;
                string key(reinterpret_cast<const char *>(b.data() + cursor), len);
                if (!len || key.find(char(0)) != key.npos)
                    return false;
                if (table)
                    imports.push_back(std::move(key));
                else if (offset & 0x80000000u) {
                    if (!exportedVars.emplace(key, offset & 0x7fffffff).second)
                        return false;
                } else if (!exports.emplace(key, ids.at(offset)).second)
                    return false;
                cursor += len + 1;
            }
        }
        if (cursor != start)
            return false;
        // The outer stream starts with JMPs over function bodies. Its last
        // CALL/POP/PUSH 0/EXIT/POP sequence names the startup function.
        if (end < size && code[end] == 0x23) {
            if (size - end < 13 || code[end + 5] != 5 || code[end + 6] != 0x30 ||
                le(code + end + 7) || code[end + 11] != 0x2f || code[end + 12] != 5)
                return false;
            boot = le(code + end + 1);
            if (boot >= functions.size() || functions[boot].args)
                return false;
        }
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
            op.offset = index;
            op.kind = code[p++];
            switch (op.kind) {
            case 0x00:
            case 0x22:
            case 0x25:
            case 0x28:
            case 0x29:
            case 0x2a:
            case 0x2b:
            case 0x2c:
            case 0x2d:
            case 0x2e:
            case 0x44:
            case 0x46:
            case 0x47:
            case 0x51:
            case 0x52:
            case 0x60:
            case 0x61:
            case 0x83:
            case 0x84:
            case 0x86:
            case 0x88:
            case 0x89:
            case 0x8b:
            case 0x8c:
            case 0x8d:
            case 0x8e:
            case 0x8f:
            case 0x91:
            case 0x92:
            case 0x94:
            case 0xa0:
            case 0xb1:
            case 0xb2:
            case 0xb3:
            case 0xc0:
            case 0xc1:
            case 0xd2:
            case 0xe0:
            case 0xe1:
            case 0xe2:
            case 0xe3:
            case 0xf0:
            case 0xf1:
            case 0xf2:
            case 0xf4:
            case 0xf5:
            case 0xf7:
            case 0xfc:
            case 0xfd:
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
                if (range && int64_t(int32_t(low)) + n - 1 > INT32_MAX)
                    return false;
                for (u32 j = range ? 0 : 1; j < n; ++j) {
                    u32 key = range ? low + j : le(table + 8 * j);
                    auto dest = index + le(table + (range ? 12 + j * 4 : 4 + j * 8));
                    if (!branch.targets.emplace(key, dest).second)
                        return false;
                }
                break;
            }
            case 0xf3:
                if (p >= end)
                    return false;
                op.arg = code[p++];
                break;
            case 0x39:
            case 0x3b:
            case 0x3d:
            case 0x3f:
                if (p >= end || !(op.dimensions = code[p++]) || op.dimensions > 16)
                    return false;
                [[fallthrough]];
            case 0x23:
            case 0x31:
            case 0x3c:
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
                if (op.kind == 0x23) {
                    if ((op.arg & 0x80000000u) ? (op.arg & 0x7fffffffu) >= imports.size()
                                               : op.arg >= functions.size())
                        return false;
                } else if (op.kind == 0x45) {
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
        for (auto &fn : functions) {
            auto header = address.at(fn.offset);
            if (header >= ops.size() || ops[header].kind != 0x24 || header + 1 >= ops[header].arg)
                return false;
            fn.first = header + 1;
            fn.end = ops[header].arg;
        }
        entry = functions[boot == none ? 0 : boot].first;
        return !ops.empty();
    }
};

} // namespace ism
