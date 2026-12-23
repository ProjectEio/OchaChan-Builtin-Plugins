#pragma once
#include "package.hpp"
#include "archive_resources.hpp"
#include "runtime/reader.hpp"

namespace slg {
using namespace ocha::playback;

// SD 3.x commands start with an opcode followed by the source file and
// line numbers (both little-endian words). JUMP addresses are SD offsets.
struct Program : Resources {
    struct Command {
        u8 op;
        u32 next;
        string message;
    };
    map<u32, Command> code;
    string issue;
    bool compile(const string &source) {
        auto data = read(source, 16u << 20);
        auto names = read(source.substr(0, source.size() - 3) + ".sfn", 4u << 20);
        if (data.empty() || names.empty() || names.size() % 64)
            return false;
        size_t cursor = 0;
        auto field = [&](string &s) {
            if (cursor >= data.size())
                return false;
            auto begin = (const char *)data.data() + cursor;
            auto end = (const char *)memchr(begin, 0, min<size_t>(8192, data.size() - cursor));
            if (!end)
                return false;
            s = utf8(string_view(begin, end - begin));
            cursor += end - begin + 1;
            return s.find("\xef\xbf\xbd") == string::npos;
        };
        while (cursor < data.size()) {
            if (data.size() - cursor < 5 || code.size() >= 100000)
                return false;
            u32 at = u32(cursor);
            auto op = data[cursor];
            auto file = le16(data.data() + cursor + 1), line = le16(data.data() + cursor + 3);
            if (file >= names.size() / 64)
                return false;
            cursor += 5;
            auto &cmd = code[at];
            cmd.op = op;
            if (op == 0x0f) {
                if (data.size() - cursor < 9)
                    return false;
                cursor += 8; // scenario string and message sequence numbers
                if (!field(cmd.message) || cursor == data.size())
                    return false;
                const unsigned count = data[cursor++];
                if (count > 64)
                    return false;
                for (unsigned i = 0; i < count; ++i) {
                    string part;
                    if (!field(part) || data.size() - cursor < 11 ||
                        cmd.message.size() + part.size() > 32768)
                        return false;
                    cursor += 11; // per-run flags, style and two signed parameters
                    if (!cmd.message.empty() && !part.empty())
                        cmd.message += '\n';
                    cmd.message += part;
                }
                if (cmd.message.empty())
                    return false;
            } else if (op == 0x13) {
                if (data.size() - cursor < 4)
                    return false;
                cmd.next = le(data.data() + cursor);
                cursor += 4;
                continue;
            } else if (op != 0x11 && op != 0x2d) {
                issue = "SD 文件 " + to_string(file) + " 第 " + to_string(line) +
                        " 行未支持的指令 " + to_string(op);
                return false;
            }
            cmd.next = u32(cursor);
        }
        for (auto &[pos, cmd] : code)
            if (cmd.op != 0x2d && !code.count(cmd.next))
                return false;
        fingerprint = ocha::runtime::fnv1a(data.data(), u32(data.size()));
        return !code.empty();
    }
};
struct Machine {
    static constexpr int width = 800, height = 600;
    const Program *book = nullptr;
    Scene scene;
    Bookmark mark;
    string text;
    vector<Choice> choices;
    u32 pc = 0;
    set<u32> seen;
    bool ended = false;
    bool step(int answer = -1) {
        if (ended || answer != -1)
            return false;
        text.clear();
        while (seen.insert(pc).second) {
            const auto &cmd = book->code.at(pc);
            pc = cmd.next;
            if (cmd.op == 0x2d) {
                ended = text.empty();
                return false;
            }
            if (cmd.op == 0x0f) {
                if (text.size() + cmd.message.size() > 32768)
                    return false;
                if (!text.empty())
                    text += '\n';
                text += cmd.message;
            }
            if (cmd.op == 0x11) {
                if (text.empty() || mark.page >= 50000)
                    return false;
                ++mark.page;
                return true;
            }
        }
        return false;
    }
    bool restore(const Program &arc, const string &, const Bookmark &saved) {
        if (saved.count || !saved.page || saved.page > 50000)
            return false;
        book = &arc;
        while (mark.page < saved.page)
            if (!step())
                return false;
        return true;
    }
};
struct Runtime : Reader<Machine, Program> {
    Runtime() : Reader("slg") {}
    int onParse(ocha_session env) {
        stop();
        string name = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(name.c_str()))
            return OCHA_API_ERROR;
        path = ocha_data_dir(env);
        if (lower(name).ends_with(".sd")) {
            string root = name.substr(0, name.rfind('/') + 1);
            registerLooseAsset(arc, name.substr(root.size()), path + "/" + name);
            auto list = ocha_list_files(env, ".sfn");
            char file[1025];
            while (ocha_next_path(&list, file, sizeof(file)) > 0) {
                if (ocha_valid_path(file) && string_view(file).starts_with(root))
                    registerLooseAsset(arc, file + root.size(), path + "/" + file);
            }
        } else if (!readArchiveResources<ocha::pack::mountSlgSzs>(arc, path + "/" + name))
            return ocha_index_only(env, "SZS100 目录损坏或版本不支持");
        entry.clear();
        for (auto &[key, item] : arc.files) {
            if (!key.ends_with(".sd"))
                continue;
            if (!entry.empty())
                return ocha_index_only(env, "SZS 内存在多个 SD 入口");
            entry = key;
        }
        if (entry.empty() || !arc.compile(entry))
            return ocha_index_only(env, arc.issue.empty()
                                            ? "需要匹配的明文 SLG 3.x SD、SFN 和正确的指令边界"
                                            : arc.issue.c_str());
        Machine check;
        if (!check.restore(arc, entry, Bookmark{1}))
            return ocha_index_only(env, "SD 未到达有效点击等待");
        while (check.step()) {
        }
        if (!check.ended)
            return ocha_index_only(env, "SD 进入循环或缺少明确的等待与结束");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "SLG System SD");
        return OCHA_READY;
    }
};
} // namespace slg
