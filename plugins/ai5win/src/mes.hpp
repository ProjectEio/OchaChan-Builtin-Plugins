#pragma once
#include "runtime/scene_state.hpp"

namespace ai5win {
using namespace ocha::playback;
inline string cleanField(const string &s) {
    auto a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
    if (a == string::npos)
        return {};
    auto value = s.substr(a, b + 1 - a);
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
        return value.substr(1, value.size() - 2);
    return value;
}
inline string startScript(const string &ini) {
    string group, entry;
    for (size_t pos = 0; pos < ini.size();) {
        auto end = ini.find('\n', pos);
        auto line = cleanField(ini.substr(pos, end - pos));
        pos = end == string::npos ? ini.size() : end + 1;
        if (line.empty() || line[0] == ';' || line[0] == '#')
            continue;
        if (line.front() == '[' && line.back() == ']') {
            group = lower(cleanField(line.substr(1, line.size() - 2)));
            continue;
        }
        auto eq = line.find('=');
        if (eq == string::npos)
            continue;
        string key = lower(cleanField(line.substr(0, eq))), value = cleanField(line.substr(eq + 1));
        if (group == "config" && key == "startmes")
            entry = resourceName(value);
        if (group == "file" &&
            ((key == "barcmes" && value != "0") || (key == "mes" && !value.empty())))
            return {};
    }
    if (!entry.ends_with(".mes") || !ocha_valid_path(entry.c_str()))
        return {};
    return entry;
}

// Standard AI5 instruction table. Addresses are offsets into the current MES.
// Keep the loaded modules stable while procedures still refer to their code.
struct Program {
    struct Address {
        const Bytes *file = nullptr;
        u32 pos = 0;
    };
    Address ip;
    vector<Address> stack;
    unordered_map<u32, Address> procs;
    map<string, Bytes> modules;
    const Resources *arc = nullptr;
    array<u32, 256> words{}, dwords{};
    array<u8, 65536> flags{};
    size_t total = 0;
    u32 budget = 0;
    string error;
    bool fail(const string &s) {
        if (error.empty())
            error = "MES 偏移 " + to_string(ip.pos) + "，" + s;
        return false;
    }
    bool enter(const string &name, bool call) {
        if (!ocha_valid_path(name.c_str()) || !name.ends_with(".mes"))
            return fail("无效的剧本路径");
        if (!modules.count(name)) {
            if (modules.size() >= 128)
                return fail("剧本数量超限");
            auto bytes = arc->read(name, 8u << 20);
            if (bytes.empty() || (total += bytes.size()) > (32u << 20))
                return fail("无法读取 " + name);
            modules.emplace(name, std::move(bytes));
        }
        if (call) {
            if (stack.size() >= 64)
                return fail("调用栈超限");
            stack.push_back(ip);
        }
        ip = {&modules.at(name), 0};
        return true;
    }
    u32 fetch(size_t size = 1) {
        if (!ip.file || ip.pos > ip.file->size() || size > ip.file->size() - ip.pos) {
            fail("指令截断");
            return 0;
        }
        auto p = ip.file->data() + ip.pos;
        ip.pos += u32(size);
        return size == 1 ? *p : size == 2 ? le16(p) : le(p);
    }
    bool jump(u32 offset) {
        if (offset >= ip.file->size())
            return fail("跳转目标越界");
        ip.pos = offset;
        return true;
    }
    bool expr(u32 &result) {
        array<u32, 128> values{};
        size_t n = 0;
        for (int i = 0; i < 1024 && error.empty(); ++i) {
            u32 op = fetch();
            if (op == 0xff) {
                if (n != 1)
                    return fail("表达式栈错误");
                result = values[0];
                return true;
            }
            if (op >= 0xe0 && op <= 0xf0) {
                if (n < 2)
                    return fail("表达式缺少操作数");
                auto b = values[--n];
                auto &a = values[n - 1];
                switch (op) {
                case 0xe0:
                    a += b;
                    break;
                case 0xe1:
                    a -= b;
                    break;
                case 0xe2:
                    a *= b;
                    break;
                case 0xe3:
                    if (!b)
                        return fail("除数为零");
                    a /= b;
                    break;
                case 0xe4:
                    if (!b)
                        return fail("除数为零");
                    a %= b;
                    break;
                case 0xe6:
                    a = a && b;
                    break;
                case 0xe7:
                    a = a || b;
                    break;
                case 0xe8:
                    a &= b;
                    break;
                case 0xe9:
                    a |= b;
                    break;
                case 0xea:
                    a ^= b;
                    break;
                case 0xeb:
                    a = a < b;
                    break;
                case 0xec:
                    a = a > b;
                    break;
                case 0xed:
                    a = a <= b;
                    break;
                case 0xee:
                    a = a >= b;
                    break;
                case 0xef:
                    a = a == b;
                    break;
                case 0xf0:
                    a = a != b;
                    break;
                default:
                    return fail("未实现的运算 " + to_string(op));
                }
            } else if (op == 0xf4) {
                if (!n || values[n - 1] >= flags.size())
                    return fail("标记索引越界");
                values[n - 1] = flags[values[n - 1]];
            } else {
                if (n == values.size())
                    return fail("表达式栈超限");
                if (op < 0x80)
                    values[n++] = op;
                else if (op == 0x80)
                    values[n++] = words[fetch()];
                else if (op == 0xf1)
                    values[n++] = fetch(2);
                else if (op == 0xf2)
                    values[n++] = fetch(4);
                else if (op == 0xf3)
                    values[n++] = flags[fetch(2)];
                else if (op == 0xf6)
                    values[n++] = dwords[fetch()];
                else
                    return fail("未知表达式指令 " + to_string(op));
            }
        }
        return fail("表达式过长");
    }
    bool assign(u32 op) {
        u32 i = 0;
        if (op == 5) {
            if (!expr(i))
                return false;
        } else
            i = fetch(op == 3 ? 2 : 1);
        do {
            u32 value;
            if (!expr(value))
                return false;
            if (op == 3 || op == 5) {
                if (i >= flags.size())
                    return fail("标记索引越界");
                flags[i] = u8(value);
            } else {
                if (i >= words.size())
                    return fail("变量索引越界");
                if (op == 4)
                    words[i] = value & 0xffff;
                else
                    dwords[i] = value;
            }
            ++i;
        } while (fetch());
        return error.empty();
    }
    struct Arg {
        u32 type = 0, number = 0;
        string name;
    };
    bool params(vector<Arg> &args) {
        while (auto kind = fetch()) {
            if (args.size() >= 32)
                return fail("参数过多");
            Arg a;
            a.type = kind;
            if (kind == 1) {
                size_t start = ip.pos;
                while (fetch())
                    if (ip.pos - start > 1024)
                        return fail("文件名过长");
                if (!error.empty())
                    return false;
                a.name =
                    resourceName(utf8({(const char *)ip.file->data() + start, ip.pos - 1 - start}));
            } else if (kind != 2 || !expr(a.number))
                return fail("参数类型无效");
            args.push_back(std::move(a));
        }
        return error.empty();
    }
    bool dialogue(string &out, bool full) {
        size_t begin = ip.pos;
        while (ip.pos < ip.file->size()) {
            auto ch = (*ip.file)[ip.pos];
            if (!ch)
                break;
            bool pair = (ch >= 0x81 && ch <= 0x9f) || (ch >= 0xe0 && ch <= 0xef) ||
                        (ch >= 0xfa && ch <= 0xfc);
            if (pair != full)
                break;
            if (!pair && ch < 0x20 && ch != '\n' && ch != '\r' && ch != '\t')
                return fail("文本编码无效");
            fetch();
            if (pair) {
                auto second = fetch();
                if (second < 64 || second == 127 || second > 252)
                    return fail("双字节文本截断");
            }
            if (ip.pos - begin > 8192)
                return fail("文本过长");
        }
        if (ip.pos >= ip.file->size() || ip.pos == begin)
            return fail("文本块无效");
        out += utf8({(const char *)ip.file->data() + begin, ip.pos - begin});
        if (!(*ip.file)[ip.pos])
            ++ip.pos;
        return out.size() <= 16384 || fail("单页内容过长");
    }
};
} // namespace ai5win
