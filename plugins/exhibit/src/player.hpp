#pragma once
#include "runtime/reader.hpp"

namespace exhibit {
using namespace ocha::playback;
struct Rld : Resources {
    Bytes data;
    u32 count = 0, first = 0;
    bool load(const string &path) {
        auto n = fileSize(path);
        if (n < 16 || n > 32u << 20)
            return false;
        data = Entry{path, 0, u32(n)}.read();
        if (data.size() != n || memcmp(data.data(), "\0DLR", 4) || le(data.data() + 4) != 1)
            return false;
        first = le(data.data() + 8);
        count = le(data.data() + 12);
        if (first < 16 || first >= n || !count || count > 50000 || count > (n - first) / 4)
            return false;
        fingerprint = ocha::runtime::fnv1a(data.data(), u32(data.size()));
        return true;
    }
};
struct Machine {
    static constexpr int width = 800, height = 600;
    const Rld *script = nullptr;
    Scene scene;
    vector<Choice> choices;
    Bookmark mark;
    string text, chapter, error;
    u32 pc = 0, position = 0;
    bool ended = false;
    bool field(string &out) {
        if (position >= script->data.size())
            return false;
        auto begin = (const char *)script->data.data() + position;
        auto end =
            (const char *)memchr(begin, 0, min<size_t>(8192, script->data.size() - position));
        if (!end)
            return false;
        out = utf8(string_view(begin, end - begin));
        position += u32(end - begin) + 1;
        return out.find("\xef\xbf\xbd") == string::npos;
    }
    bool fail(string reason) {
        error = "RLD 第 " + to_string(pc) + " 条指令" + reason;
        return false;
    }
    bool step(int answer = -1) {
        if (ended || answer != -1)
            return false;
        const auto &bytes = script->data;
        while (pc < script->count) {
            ++pc;
            if (bytes.size() - position < 4)
                return fail("缺少操作码");
            u32 word = le(bytes.data() + position);
            position += 4;
            u32 op = word & 65535, numbers = (word >> 16) & 255, strings = (word >> 24) & 15;
            if (word >> 28 || numbers > (bytes.size() - position) / 4)
                return fail("标志或整数参数无效");
            position += numbers * 4;
            switch (op) {
            case 0x0c:
                if (strings != 1 || !field(chapter))
                    return fail("场景标题不完整");
                break;
            case 0x1c: {
                string speaker, line;
                if (numbers != 7 || strings != 2 || !field(speaker) || !field(line) || line.empty())
                    return fail("对白参数不完整");
                text = speaker.empty() ? line : speaker + "\n" + line;
                ++mark.page;
                return true;
            }
            case 0x15:
                return fail("包含暂未支持的选择分支");
            default:
                return fail("未支持的操作码 " + to_string(op));
            }
        }
        if (position != bytes.size())
            return fail("之后存在未执行的内容");
        ended = true;
        return false;
    }
    bool restore(const Rld &file, const string &, const Bookmark &saved) {
        if (!saved.page || saved.page > file.count || saved.count)
            return false;
        script = &file;
        position = file.first;
        while (mark.page < saved.page)
            if (!step())
                return false;
        return true;
    }
};
struct Runtime : Reader<Machine, Rld> {
    Runtime() : Reader("exhibit") {}
    int onParse(ocha_session env) {
        stop();
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()) || !lower(entry).ends_with(".rld"))
            return ocha_index_only(env, "GYU 只包含图像，缺少 RLD 剧本");
        auto base = entry.substr(0, entry.rfind('/') + 1);
        auto list = ocha_list_files(env, ".rld");
        char item[1025];
        while (ocha_next_path(&list, item, sizeof(item)) > 0) {
            if (string_view(item).starts_with(base) && entry != item)
                return ocha_index_only(env, "暂不支持多文件 RLD 场景调度");
        }
        path = ocha_data_dir(env);
        if (!arc.load(path + "/" + entry))
            return ocha_index_only(env, "需要独立的明文 RLD v1 场景");
        Machine check;
        if (!check.restore(arc, entry, Bookmark{1}))
            return ocha_index_only(env, check.error.empty() ? "RLD 没有可显示的对白"
                                                            : check.error.c_str());
        title = check.chapter.empty() ? ocha_get(env, OCHA_FIELD_TITLE) : check.chapter;
        while (check.step()) {
        }
        if (!check.ended)
            return ocha_index_only(env, check.error.c_str());
        ocha_set(env, OCHA_FIELD_RUNTIME, "ExHIBIT RLD");
        return OCHA_READY;
    }
};
} // namespace exhibit
