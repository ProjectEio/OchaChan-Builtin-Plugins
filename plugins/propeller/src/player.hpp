#pragma once
#include "runtime/reader.hpp"

namespace propeller {
using namespace ocha::playback;

// The two MSC label lists store offsets relative to the first instruction.
// Integer fields are little endian, while the opcode occupies two bytes
// in major/minor order. A string has a length, not a trailing NUL.
struct Msc : Resources {
    Bytes document;
    u32 start = 0;
    bool header() {
        if (document.size() < 16 || le16(document.data()))
            return false;
        start = le(document.data() + 2);
        if (start < 14 || start >= document.size())
            return false;
        size_t p = 6;
        for (int bank = 0; bank < 2; ++bank) {
            if (p + 4 > start)
                return false;
            auto bytes = le(document.data() + p);
            p += 4;
            if (bytes % 9 || bytes > start - p || bytes > 900000)
                return false;
            set<u32> labels;
            for (auto end = p + bytes; p < end; p += 9) {
                auto label = le(document.data() + p + 1), offset = le(document.data() + p + 5);
                if (document[p] || offset >= document.size() - start ||
                    !labels.insert(label).second)
                    return false;
            }
        }
        fingerprint = ocha::runtime::fnv1a(document.data(), u32(document.size()));
        return p == start;
    }
    bool labelsValid(const set<u32> &opcodes) const {
        size_t pos = 6;
        for (int bank = 0; bank < 2; ++bank) {
            auto n = le(document.data() + pos);
            pos += 4;
            for (auto end = pos + n; pos < end; pos += 9)
                if (!opcodes.count(start + le(document.data() + pos + 5)))
                    return false;
        }
        return true;
    }
};
struct Machine {
    static constexpr int width = 800, height = 600;
    Scene scene;
    Bookmark mark;
    vector<Choice> choices;
    string text, gameTitle, chapter, error;
    const Msc *file = nullptr;
    u32 pc = 0;
    bool ended = false;
    set<u32> boundaries;
    bool field(string &out) {
        auto &b = file->document;
        if (b.size() - pc < 4)
            return false;
        auto length = le(b.data() + pc);
        pc += 4;
        if (length > b.size() - pc || length > 8192 || memchr(b.data() + pc, 0, length))
            return false;
        string raw = utf8(string_view((const char *)b.data() + pc, length));
        pc += length;
        if (raw.find("\xef\xbf\xbd") != string::npos)
            return false;
        out.clear();
        for (size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] == '_' && i + 1 < raw.size() && raw[i + 1] == 'r') {
                out += '\n';
                ++i;
            } else
                out += raw[i];
        }
        return true;
    }
    bool step(int answer = -1) {
        if (answer != -1 || ended)
            return false;
        auto &b = file->document;
        while (pc < b.size()) {
            error = "MSC 偏移 " + to_string(pc) + " 参数无效或指令未支持";
            boundaries.insert(pc);
            if (b.size() - pc < 2 || boundaries.size() > 100000)
                return false;
            auto op = unsigned(b[pc]) * 256 + b[pc + 1];
            pc += 2;
            if (op == 0x100) {
                if (!field(gameTitle))
                    return false;
                continue;
            }
            if (op != 0x10d && op != 0x500)
                return false;
            if (b.size() - pc < 5 || b[pc] != 0)
                return false;
            pc += 5;
            if (op == 0x10d) {
                string param;
                if (!field(chapter) || !field(param))
                    return false;
            } else {
                if (!field(text) || text.empty() || mark.page >= 50000)
                    return false;
                ++mark.page;
                return true;
            }
        }
        error.clear();
        ended = true;
        return false;
    }
    bool restore(const Msc &arc, const string &, const Bookmark &saved) {
        if (!saved.page || saved.count || saved.page > 50000)
            return false;
        file = &arc;
        pc = arc.start;
        while (mark.page < saved.page)
            if (!step())
                return false;
        return true;
    }
};
struct Runtime : Reader<Machine, Msc> {
    Runtime() : Reader("propeller") {}
    int onParse(ocha_session env) {
        stop();
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()) || !lower(entry).ends_with(".msc"))
            return ocha_index_only(env, "PAK0 暂不支持运行，需要独立 MSC");
        path = ocha_data_dir(env);
        auto full = path + "/" + entry;
        auto n = fileSize(full);
        if (!n || n > (16u << 20))
            return ocha_index_only(env, "MSC 文件长度无效");
        arc.document = Entry{full, 0, u32(n)}.read();
        if (!arc.header())
            return ocha_index_only(env, "MSC 标签表损坏");
        Machine check;
        if (!check.restore(arc, entry, Bookmark{1}))
            return ocha_index_only(env, check.error.empty() ? "MSC 缺少对话" : check.error.c_str());
        title = check.gameTitle.empty() ? ocha_get(env, OCHA_FIELD_TITLE) : check.gameTitle;
        while (check.step()) {
        }
        if (!check.ended)
            return ocha_index_only(env, check.error.c_str());
        if (!arc.labelsValid(check.boundaries))
            return ocha_index_only(env, "MSC 标签未指向指令开头");
        ocha_set(env, OCHA_FIELD_RUNTIME, "Propeller MSC");
        return OCHA_READY;
    }
};
} // namespace propeller
