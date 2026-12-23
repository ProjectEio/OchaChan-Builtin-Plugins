#pragma once
#include "config.hpp"

namespace taskforce {
inline bool identifierChar(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}
inline bool identifier(string_view value) {
    return !value.empty() && value.size() <= 128 &&
           all_of(value.begin(), value.end(), identifierChar);
}
inline vector<string> arguments(string_view s) {
    vector<string> result;
    if (s.empty())
        return result;
    size_t first = 0;
    bool quote = false;
    int parens = 0;
    for (size_t i = 0; i <= s.size(); ++i) {
        if (i == s.size() || (!quote && !parens && s[i] == ',')) {
            auto part = trim(s.substr(first, i - first));
            if (part.empty() || result.size() >= 96)
                return {};
            result.emplace_back(part);
            first = i + 1;
        } else if (s[i] == '"')
            quote = !quote;
        else if (!quote && s[i] == '(')
            ++parens;
        else if (!quote && s[i] == ')' && --parens < 0)
            return {};
    }
    if (quote || parens)
        return {};
    return result;
}
inline bool quoted(string_view raw, string &out) {
    if (raw.size() < 2 || raw.front() != '"' || raw.back() != '"')
        return false;
    raw = raw.substr(1, raw.size() - 2);
    if (raw.find('"') != raw.npos)
        return false;
    out = raw;
    return true;
}

struct Instruction {
    enum Kind { Builtin, Call, Assignment, Page, Conditional } kind = Builtin;
    string op, arg;
    u32 source = 0, line = 0;
    size_t match = 0;
    bool parse(string_view text) {
        if (text.empty() || text.size() > 16384)
            return false;
        if (u8(text.front()) >= 128) {
            kind = Page;
            arg = text;
            return true;
        }
        if (text.front() == '@') {
            kind = Call;
            arg = lower(string(trim(text.substr(1))));
            return identifier(arg);
        }
        size_t n = 0;
        while (n < text.size() && identifierChar(text[n]))
            ++n;
        if (!n || n > 128)
            return false;
        op = lower(string(text.substr(0, n)));
        auto rest = trim(text.substr(n));
        if (rest.starts_with('=') || rest.starts_with('(')) {
            kind = Assignment;
            arg = text;
            return true;
        }
        if (n != text.size() && text[n] != ' ' && text[n] != '\t')
            return false;
        if (op == "if")
            kind = Conditional;
        arg = rest;
        return true;
    }
};
struct Program : Data {
    Config config;
    struct Item {
        string name, description;
        int price = 0, type = 0, characters = 0;
    };
    map<int, Item> catalog;
    u32 scriptSeed = 0;
    vector<string> units;
    vector<Instruction> code;
    map<string, size_t> labels, macros;
    size_t sourceBytes = 0;
    string position(const Instruction &ins) const {
        return (ins.source < units.size() ? units[ins.source] : "?") + ":" + to_string(ins.line);
    }
    template <class Fn> bool lines(const string &file, Fn emit) {
        string src;
        if (!source(file, src))
            return false;
        sourceBytes += src.size();
        if (sourceBytes > (48u << 20))
            return fail("Taskforce 脚本总长度超限");
        string_view s = src;
        unsigned row = 0;
        while (!s.empty()) {
            ++row;
            auto n = s.find('\n');
            string_view raw = trim(s.substr(0, n));
            s.remove_prefix(n == s.npos ? s.size() : n + 1);
            if (raw.size() > 16384)
                return fail(file + " 单行脚本过长");
            if (raw.empty() || raw.starts_with('#'))
                continue;
            bool quoted = false;
            for (size_t i = 0; i < raw.size(); ++i) {
                if (raw[i] == '"')
                    quoted = !quoted;
                if (!quoted && raw[i] == '#') {
                    raw = trim(raw.substr(0, i));
                    break;
                }
            }
            if (!raw.empty() && !emit(raw, row))
                return error.empty() ? fail(file + ":" + to_string(row) + " 语法或引用错误")
                                     : false;
        }
        return true;
    }
    bool compile(const string &file) {
        if (units.size() >= 2048 || std::find(units.begin(), units.end(), file) != units.end())
            return false;
        u32 index = u32(units.size());
        units.push_back(file);
        size_t start = string::npos;
        vector<size_t> loops;
        auto append = [&](string_view raw, u32 row) {
            Instruction ins;
            ins.source = index;
            ins.line = row;
            if (code.size() >= 500000 || !ins.parse(raw))
                return false;
            if (ins.kind == Instruction::Builtin) {
                auto &op = ins.op;
                if (op == "macro" || op == "label") {
                    auto key = lower(ins.arg);
                    // In authoring files a run of dashes after a macro name
                    // can also be used as a visual section separator.
                    if (auto tail = key.find("---");
                        tail != key.npos && key.find_first_not_of('-', tail) == key.npos)
                        key.resize(tail);
                    if (!identifier(key))
                        return false;
                    if (op == "macro") {
                        if (start != string::npos || !loops.empty() ||
                            !macros.emplace(key, code.size() + 1).second)
                            return false;
                        start = code.size();
                    } else if (!labels.emplace(key, code.size() + 1).second)
                        return false;
                } else if (op == "endm" || op == "endmacro") {
                    if (start == string::npos || !loops.empty() || !ins.arg.empty())
                        return false;
                    code[start].match = code.size() + 1;
                    ins.match = start;
                    start = string::npos;
                } else if (op == "for") {
                    if (loops.size() >= 32)
                        return false;
                    loops.push_back(code.size());
                } else if (op == "next") {
                    if (loops.empty() || !ins.arg.empty())
                        return false;
                    ins.match = loops.back();
                    code[loops.back()].match = code.size() + 1;
                    loops.pop_back();
                }
            }
            code.push_back(std::move(ins));
            return true;
        };
        return lines(file, append) && start == string::npos && loops.empty();
    }
    bool load(const string &xml, const string &dat) {
        u64 size = fileSize(xml);
        if (!size || size > 262144)
            return fail("缺少对应的 taskforce.xml 或配置过大");
        auto raw = Entry{xml, 0, u32(size)}.read();
        if (raw.empty())
            return fail("Taskforce XML 无法读取");
        string_view view(reinterpret_cast<const char *>(raw.data()), raw.size());
        if (!config.parse(view))
            return fail("Taskforce XML 格式、分辨率或目录不完整");
        mix(view);
        if (lower(dat.substr(dat.find_last_of("/\\") + 1)) != config.folder + ".dat")
            return fail("Taskforce XML 与 DAT 的名称不一致");
        if (!mount(dat))
            return false;
        auto include = [&](string_view raw, unsigned) {
            auto file = pathKey(string(raw));
            return !file.empty() && compile(file);
        };
        if (!lines("scripts/defines.ini", include))
            return false;
        auto first = code.size();
        if (!lines("scripts/scripts.ini", include))
            return false;
        if (code.size() == first)
            return fail("Taskforce 没有可执行剧本");
        // A table edit must invalidate saves without reshuffling script RNG.
        scriptSeed = fingerprint;
        if (files.contains("system/item/item.csv")) {
            auto parseItem = [&](string_view line, unsigned) {
                auto fields = arguments(line);
                int id;
                Item item;
                if (fields.size() != 6 || !number(fields[0], id) || id <= 0 || id > 65535 ||
                    !number(fields[2], item.price) || item.price < 0 ||
                    !number(fields[4], item.type) || !number(fields[5], item.characters) ||
                    catalog.size() >= 4096 || fields[1].size() > 512)
                    return false;
                item.name = fields[1];
                item.description = fields[3];
                return catalog.emplace(id, std::move(item)).second;
            };
            if (!lines("system/item/item.csv", parseItem))
                return false;
        }
        return true;
    }
};
} // namespace taskforce
