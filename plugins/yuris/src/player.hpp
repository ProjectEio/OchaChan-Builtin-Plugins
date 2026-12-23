#pragma once
#include "runtime/reader.hpp"

namespace yuris {
using namespace ocha::playback;
struct Book : Resources {
    enum Kind { Append, Break, Wait, Page, Speaker };
    struct Operation {
        Kind kind;
        string arg;
    };
    struct Command {
        string name;
        u8 attributes;
    };
    vector<Command> commands;
    vector<Operation> code;
    string error;
    u32 version = 0;
    bool dictionary(const Bytes &data) {
        if (data.size() < 16 || memcmp(data.data(), "YSCM", 4))
            return false;
        version = le(data.data() + 4);
        auto n = le(data.data() + 8);
        if (!n || n > 256)
            return false;
        size_t p = 16;
        auto token = [&](string &out) {
            if (p >= data.size())
                return false;
            auto begin = (const char *)data.data() + p;
            auto end = (const char *)memchr(begin, 0, min<size_t>(data.size() - p, 512));
            if (!end)
                return false;
            out.assign(begin, end);
            p += out.size() + 1;
            return true;
        };
        for (u32 i = 0; i < n; ++i) {
            string name;
            if (!token(name) || name.empty() || p >= data.size())
                return false;
            auto count = data[p++];
            commands.push_back({name, count});
            for (unsigned j = 0; j < count; ++j) {
                string attr;
                if (!token(attr) || data.size() - p < 2)
                    return false;
                p += 2;
            }
        }
        fingerprint = ocha::runtime::fnv1a(data.data(), u32(data.size()));
        return p == data.size();
    }
    bool emit(Kind kind, string arg = {}) {
        if (code.size() >= 100000)
            return false;
        code.push_back({kind, std::move(arg)});
        return true;
    }
    bool words(string_view raw, bool expression) {
        if (expression) {
            if (raw.size() < 5 || raw.front() != 'M' ||
                le16((const u8 *)raw.data() + 1) != raw.size() - 3)
                return false;
            raw.remove_prefix(3);
            if ((raw[0] != '"' && raw[0] != 39) || raw.back() != raw[0])
                return false;
            raw = raw.substr(1, raw.size() - 2);
        }
        size_t start = 0;
        auto flush = [&](size_t until) {
            if (start == until)
                return true;
            auto value = utf8(raw.substr(start, until - start));
            return value.find("\xef\xbf\xbd") == string::npos && emit(Append, std::move(value));
        };
        for (size_t i = 0; i < raw.size(); ++i) {
            u8 a = raw[i];
            if (!a)
                return false;
            if (a == 0xef || (expression && a == '\\')) {
                if (i + 1 == raw.size() || !flush(i))
                    return false;
                u8 b = raw[++i];
                if (a == 0xef ? b == 0xf0 : b == 'n') {
                    if (!emit(Break))
                        return false;
                } else if (a == 0xef ? b == 0xf2 : b == 'p') {
                    if (!emit(Page))
                        return false;
                } else if (a == 0xef ? b == 0xf3 : b == 'c') {
                    if (!emit(Wait))
                        return false;
                } else
                    return false;
                start = i + 1;
            } else if ((a >= 0x81 && a <= 0x9f) || (a >= 0xe0 && a <= 0xfc)) {
                if (++i == raw.size())
                    return false;
            }
        }
        return flush(raw.size());
    }
    bool compile(const Bytes &data) {
        if (data.size() < 32 || memcmp(data.data(), "YSTB", 4) || le(data.data() + 4) != version)
            return false;
        auto p = data.data();
        u32 count = le(p + 8), commandsSize = le(p + 12), descSize = le(p + 16),
            valuesSize = le(p + 20), linesSize = le(p + 24);
        if (!count || count > 100000 || commandsSize != count * 4 || descSize % 12 ||
            32ull + commandsSize + descSize + valuesSize + linesSize != data.size())
            return false;
        u32 desc = 32 + commandsSize, values = desc + descSize;
        for (u32 i = 0; i < count; ++i) {
            auto instruction = p + 32 + i * 4;
            if (instruction[0] >= commands.size())
                return false;
            auto &cmd = commands[instruction[0]];
            if (instruction[1] > cmd.attributes || desc + 12u * instruction[1] > values)
                return false;
            vector<pair<unsigned, string_view>> args;
            for (unsigned k = 0; k < instruction[1]; ++k, desc += 12) {
                auto a = p + desc;
                auto length = le(a + 4), offset = le(a + 8);
                if (le16(a) >= cmd.attributes || offset > valuesSize ||
                    length > valuesSize - offset || length > 8192)
                    return false;
                args.emplace_back(le16(a + 2),
                                  string_view((const char *)p + values + offset, length));
            }
            if (cmd.name == "WORD" || cmd.name == "_") {
                if (args.size() != 1 || (args[0].first != 0 && args[0].first != 3) ||
                    !words(args[0].second, args[0].first == 3))
                    return false;
            } else if (cmd.name == "RETURNCODE") {
                if (args.size() > 1 || (!args.empty() && !args[0].second.empty()) || !emit(Break))
                    return false;
            } else if (cmd.name == "GOSUB" && args.size() == 2 && args[0].first == 0 &&
                       args[0].second == "ES.CHAR.NAME" && args[1].first == 0) {
                if (!emit(Speaker, utf8(args[1].second)))
                    return false;
            } else {
                error = "YSTB 第 " + to_string(i + 1) + " 条指令未支持 " + utf8(cmd.name);
                return false;
            }
        }
        fingerprint = (fingerprint ^ ocha::runtime::fnv1a(p, u32(data.size()))) * 16777619u;
        return desc == values;
    }
};
struct Machine {
    static constexpr int width = 800, height = 600;
    const Book *book = nullptr;
    Scene scene;
    Bookmark mark;
    vector<Choice> choices;
    string speaker, body, text;
    size_t pc = 0;
    bool ended = false;
    bool step(int answer = -1) {
        if (ended || answer != -1)
            return false;
        while (pc < book->code.size()) {
            auto &op = book->code[pc++];
            if (op.kind == Book::Speaker)
                speaker = op.arg;
            else if (op.kind == Book::Append)
                body += op.arg;
            else if (op.kind == Book::Break)
                body += '\n';
            else {
                if (body.empty() || mark.page >= 50000)
                    return false;
                text = speaker.empty() ? body : speaker + "\n" + body;
                if (op.kind == Book::Page)
                    body.clear();
                ++mark.page;
                return true;
            }
            if (body.size() > 32768)
                return false;
        }
        ended = body.empty() || (pc && book->code.back().kind == Book::Wait);
        return false;
    }
    bool restore(const Book &arc, const string &, const Bookmark &saved) {
        if (saved.count || !saved.page || saved.page > 50000)
            return false;
        book = &arc;
        while (mark.page < saved.page)
            if (!step())
                return false;
        return true;
    }
};
struct Runtime : Reader<Machine, Book> {
    Runtime() : Reader("yuris") {}
    int onParse(ocha_session env) {
        stop();
        string dict = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(dict.c_str()))
            return OCHA_API_ERROR;
        if (lower(dict).ends_with(".ypf"))
            return ocha_index_game(env, inspectHeader);
        path = ocha_data_dir(env);
        auto base = dict.substr(0, dict.rfind('/') + 1);
        auto list = ocha_list_files(env, ".ybn");
        char item[1025];
        entry.clear();
        while (ocha_next_path(&list, item, sizeof(item)) > 0) {
            if (!ocha_valid_path(item) || !string_view(item).starts_with(base))
                continue;
            string full = path + "/" + item, key = resourceName(item + base.size());
            char prefix[4];
            if (ocha::runtime::readFileAt(full.c_str(), 0, prefix, 4) != 4)
                continue;
            auto size = fileSize(full);
            if (key == "ysc.ybn" && size <= 1u << 20)
                arc.files[key] = {full, 0, u32(size)};
            if (!memcmp(prefix, "YSTB", 4)) {
                if (!entry.empty() || size > 16u << 20)
                    return ocha_index_only(env, "YSTB 过大或有多个入口");
                entry = key;
                arc.files[key] = {full, 0, u32(size)};
            }
        }
        if (!arc.dictionary(arc.read("ysc.ybn")) || entry.empty() || !arc.compile(arc.read(entry)))
            return ocha_index_only(env, arc.error.empty() ? "需要匹配的 YSCM 命令表与独立明文 YSTB"
                                                          : arc.error.c_str());
        Machine check;
        if (!check.restore(arc, entry, Bookmark{1}))
            return ocha_index_only(env, "YSTB 未到达点击或翻页指令");
        while (check.step()) {
        }
        if (!check.ended)
            return ocha_index_only(env, "YSTB 翻页指令缺失或超限");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "YU-RIS YSTB");
        return OCHA_READY;
    }
};
} // namespace yuris
