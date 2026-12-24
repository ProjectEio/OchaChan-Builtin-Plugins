#pragma once
#include "runtime/reader.hpp"
#include "lzss.hpp"

namespace cherry {
using namespace ocha::playback;
static constexpr u32 none = UINT32_MAX;
enum Term : u32 {
    Skip = 0,
    Integer = 0x10001,
    Text = 0x20002,
    Global = 0x10004,
    Local = 0x10008,
    StringVariable = 0x10010,
    Label = 0x200020
};
struct Operand {
    u32 kind = Skip, data = 0, operation = 0;
};
struct Instruction {
    u32 op = 0, flags = 0, position = 0, target = none, operation = 0, finish = none;
    vector<Operand> args;
    vector<u32> relations;
};
struct Module {
    u32 version = 0;
    bool configuration = false;
    vector<Instruction> code;
    vector<string> strings;
    unordered_map<string, u32> labels;
    string issue;
    bool reject(string detail) {
        if (issue.empty())
            issue = std::move(detail);
        return false;
    }
    bool word(string &s, const u8 *start, u32 length) {
        if (!length || length > 8192 || start[length - 1] || memchr(start, 0, length - 1))
            return false;
        s = utf8({reinterpret_cast<const char *>(start), length - 1});
        return s.find("\xef\xbf\xbd") == string::npos;
    }
};

// SCW for GsWin3. Separate the public command area and its offsets from
// string loading. A version using unavailable text cannot be executed.
struct Directory3 {
    struct Region {
        u32 at, length;
    };
    vector<Region> text;
    vector<pair<Region, u32>> labels;
    u32 base = 0, extra = 0;
    struct Input {
        const u8 *p;
        size_t remaining;
        u32 strings;
        bool next(Operand &out) {
            if (remaining < 4)
                return false;
            if (le(p) == none) {
                p += 4;
                remaining -= 4;
                return true;
            }
            if (remaining < 36 || le(p) != 1 || le(p + 16) || le(p + 20) || le(p + 32))
                return false;
            out = {le(p + 4), le(p + 8), le(p + 12)};
            bool var = out.kind == Local || out.kind == Global || out.kind == StringVariable;
            if (!var && out.kind != Integer && out.kind != Text && out.kind != Label)
                return false;
            if ((out.kind == Text || out.kind == Label) && out.data >= strings)
                return false;
            if (le(p + 24) != u32(var) || le(p + 28) != u32(var))
                return false;
            p += 36;
            remaining -= 36;
            return true;
        }
        bool read(Instruction &op, u32 index) {
            if (op.op == 0x20) {
                if (remaining != 8 || le(p) >= strings ||
                    (le(p + 4) != none && le(p + 4) >= strings))
                    return false;
                op.args.push_back({Text, le(p)});
                if (le(p + 4) != none)
                    op.args.push_back({Text, le(p + 4)});
                return true;
            }
            if (op.op >= 0x50 && op.op <= 0x52) {
                if (remaining < 24 || le(p) != index || le(p + 12) || le(p + 16) || le(p + 20))
                    return false;
                op.target = le(p + 8);
                if (op.target <= index)
                    return false;
                if (op.op == 0x51)
                    return remaining == 24;
                if (remaining < 28)
                    return false;
                u32 terms = le(p + 24);
                if (!terms || terms > 64 || remaining != 28 + terms * 80)
                    return false;
                p += 28;
                remaining -= 28;
                for (u32 n = 0; n < terms; ++n) {
                    if (!next(op.args.emplace_back()) || !next(op.args.emplace_back()) ||
                        op.args[2 * n].kind == Skip || op.args[2 * n + 1].kind == Skip ||
                        remaining < 8 || le(p) != terms)
                        return false;
                    op.relations.push_back(le(p + 4));
                    p += 8;
                    remaining -= 8;
                }
            } else
                while (remaining) {
                    if (op.args.size() >= 128 || !next(op.args.emplace_back()))
                        return false;
                    if (op.op == 0x16 && op.args.size() == 1) {
                        if (remaining < 4)
                            return false;
                        op.operation = le(p);
                        p += 4;
                        remaining -= 4;
                    }
                }
            return !remaining;
        }
    };
    static bool link(Module &module) {
        vector<u32> nested;
        auto &code = module.code;
        for (u32 i = 0; i < code.size(); ++i) {
            auto &stmt = code[i];
            if (stmt.op == 0x50) {
                if (nested.size() >= 64)
                    return false;
                nested.push_back(i);
            } else if (stmt.op == 0x51 || stmt.op == 0x52 || stmt.op == 0x53) {
                if (nested.empty() || code[nested.back()].target != i)
                    return false;
                auto &last = code[nested.back()];
                if (last.op == 0x51 && stmt.op != 0x53)
                    return false;
                if (stmt.op == 0x53)
                    nested.pop_back();
                else
                    nested.back() = i;
            }
            if (stmt.target != none && stmt.target >= code.size())
                return false;
        }
        for (size_t i = code.size(); i > 0; --i) {
            auto &stmt = code[i - 1];
            if (stmt.op == 0x53)
                stmt.finish = u32(i);
            if (stmt.target != none) {
                stmt.finish = code[stmt.target].finish;
                if (stmt.finish == none)
                    return false;
            }
        }
        return nested.empty();
    }
    bool index(const Bytes &bytes, Module &module) {
        if (bytes.size() < 256 || bytes.size() > (32u << 20) || !module.code.empty() ||
            memcmp(bytes.data(), "SCW for GsWin3\0", 15))
            return false;
        auto ptr = bytes.data();
        if (le(ptr + 16) != 3u << 24 || le(ptr + 20) || le(ptr + 24) || le(ptr + 28) != 1)
            return false;
        u32 n = le(ptr + 32), ns = le(ptr + 36), nl = le(ptr + 40), commands = le(ptr + 44),
            stringBytes = le(ptr + 48), labelBytes = le(ptr + 52);
        u64 options = u64(le(ptr + 56)) + le(ptr + 60);
        if (!n || n > 262144 || ns > 524288 || nl > 131072 || options > 65536)
            return false;
        u32 begin = 256 + 16 * (n + ns + nl) + u32(options) * 8;
        if (u64(begin) + commands + stringBytes + labelBytes != bytes.size())
            return false;
        module.configuration = options != 0;
        module.version = 3;
        auto table = ptr + 256;
        auto start = ptr + begin;
        base = begin + commands;
        extra = base + stringBytes;
        vector<u32> offsets;
        offsets.reserve(n);
        for (u32 i = 0; i < n; ++i, table += 16) {
            auto at = le(table);
            auto top = i + 1 < n ? le(table + 16) : commands;
            if ((!i && at) || at >= top || top > commands || top - at < 24 || le(table + 4) ||
                le(table + 8) || le(table + 12))
                return false;
            auto p = start + at;
            if (le(p + 4) != top - at || le(p + 12) != i || le(p + 16) || le(p + 20))
                return false;
            auto &stmt = module.code.emplace_back();
            stmt.position = at;
            stmt.flags = le16(p);
            stmt.op = le16(p + 2);
            if (!module.configuration && stmt.flags &&
                !(stmt.op == 0 && (stmt.flags == 3 || stmt.flags == 6)))
                return false;
            Input stream{p + 24, top - at - 24, ns};
            if (!stream.read(stmt, i))
                return false;
            offsets.push_back(at);
        }
        if (module.code.back().op != 0 || module.code.back().flags != 3 || !link(module))
            return false;
        for (u32 i = 0; i < ns; ++i, table += 16) {
            u32 at = le(table), end = i + 1 < ns ? le(table + 16) : stringBytes;
            if ((!i && at) || end <= at || end > stringBytes || le(table + 4) || le(table + 12) ||
                (!module.configuration && le(table + 8) != end - at))
                return false;
            text.push_back({at, end - at});
        }
        for (u32 i = 0; i < nl; ++i, table += 16) {
            u32 at = le(table), end = i + 1 < nl ? le(table + 16) : labelBytes;
            if ((!i && at) || end <= at || end > labelBytes || le(table + 8) || le(table + 12))
                return false;
            u32 target = le(table + 4);
            auto it = lower_bound(offsets.begin(), offsets.end(), target);
            if (it == offsets.end() || *it != target)
                return false;
            labels.push_back({Region{at, end - at}, u32(it - offsets.begin())});
        }
        return true;
    }
    bool bind(const Bytes &bytes, Module &module) const {
        if (module.configuration)
            return module.reject("配置表不能用作剧情入口");
        for (auto region : text) {
            if (!module.word(module.strings.emplace_back(), bytes.data() + base + region.at,
                             region.length))
                return module.reject("SCW 3 文本不可直接读取");
        }
        for (auto &[region, pc] : labels) {
            string name;
            if (!module.word(name, bytes.data() + extra + region.at, region.length) ||
                name.empty() || !module.labels.emplace(lower(name), pc).second)
                return module.reject("SCW 3 标签格式无效或重名");
        }
        for (auto &line : module.code)
            for (auto &op : line.args)
                if (op.kind == Label) {
                    auto it = module.labels.find(lower(module.strings.at(op.data)));
                    if (it == module.labels.end())
                        return module.reject("SCW 3 未定义跳转标签");
                    op.data = it->second;
                }
        return true;
    }
};
} // namespace cherry
