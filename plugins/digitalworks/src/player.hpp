#pragma once
#include "runtime/reader.hpp"
#include "package.hpp"

namespace digitalworks {
using namespace ocha::playback;

// TAK addresses count bytes within a single scenario, not words or PAC offsets.
// Format reference: satan53x/SExtractor, tools/DigitalWorks/TECHNICAL_NOTES.md
struct Cursor {
    const Bytes &b;
    size_t pos = 0;
    u32 peek() const { return pos + 4 <= b.size() ? le(&b[pos]) : ~0u; }
    bool take(u32 word) {
        if (peek() != word)
            return false;
        pos += 4;
        return true;
    }
    bool jump(u32 &target) {
        u32 word = peek();
        if ((word & 0xff0000ff) != 0xac)
            return false;
        target = word >> 8;
        pos += 4;
        return target >= pos;
    }
    bool field(u32 tag, string &out) {
        if ((peek() & 65535) != tag)
            return false;
        pos += 4;
        auto start = pos;
        while (pos + 2 <= b.size() && b[pos] && b[pos] != 0xa9 && b[pos] != 0xab) {
            if (b[pos] < 32 || !b[pos + 1] || pos - start >= 8192)
                return false;
            pos += 2;
        }
        if (start == pos)
            return false;
        out = utf8(string_view(reinterpret_cast<const char *>(b.data() + start), pos - start));
        if (out.find("\xef\xbf\xbd") != string::npos)
            return false;
        if (pos % 4) {
            if (pos + 2 > b.size() || le16(&b[pos]))
                return false;
            pos += 2;
        }
        return take(tag + 1);
    }
};
struct Row {
    string line;
    vector<Choice> menu;
    u32 next = 0, depth = 0;
};
struct Script : Resources {
    map<u32, Row> rows;
    u32 end = 0;
    bool parse(const Bytes &b) {
        if (b.size() < 16 || b.size() % 4)
            return false;
        Cursor cur{b};
        end = u32(b.size() - 4);
        while (cur.pos < end) {
            if (rows.size() >= 50000)
                return false;
            auto &r = rows[u32(cur.pos)];
            if (cur.take(0x33a1)) {
                if (!cur.field(0xaa, r.line))
                    return false;
                while (!cur.take(0x2aa1)) {
                    u32 id = u32(r.menu.size() + 1), addr;
                    string label;
                    if (id > 12 || !cur.take(0x02a1 | (id << 16)) || !cur.jump(addr) ||
                        !cur.field(0xaa, label))
                        return false;
                    r.menu.push_back({std::move(label), int(addr)});
                }
                if (r.menu.empty())
                    return false;
            } else if ((cur.peek() & 255) == 0xac) {
                if (!cur.jump(r.next))
                    return false;
                continue;
            } else {
                string speaker;
                if ((cur.peek() & 255) == 0xa8 && !cur.field(0xa8, speaker))
                    return false;
                if (!cur.field(0xaa, r.line))
                    return false;
                if (!speaker.empty())
                    r.line = speaker + "\n" + r.line;
            }
            r.next = u32(cur.pos);
        }
        if (cur.pos != end || !cur.take(0))
            return false;
        for (auto it = rows.rbegin(); it != rows.rend(); ++it) {
            auto &r = it->second;
            if (r.menu.empty()) {
                if (r.next == end)
                    continue;
                if (!rows.contains(r.next))
                    return false;
                r.depth = rows.at(r.next).depth;
            } else {
                for (auto &opt : r.menu) {
                    auto to = u32(opt.result);
                    if (to < r.next || !rows.contains(to))
                        return false;
                    r.depth = max(r.depth, rows.at(to).depth + 1);
                }
                if (r.depth > 256)
                    return false;
            }
        }
        fingerprint = ocha::runtime::fnv1a(b.data(), u32(b.size()));
        return true;
    }
};
struct Machine {
    static constexpr int width = 640, height = 480;
    Scene scene;
    Bookmark mark;
    string text;
    vector<Choice> choices;
    const Script *script = nullptr;
    u32 pc = 0;
    bool ended = false;
    bool step(int choice = -1) {
        if (!script || ended)
            return false;
        if (!choices.empty()) {
            if (choice < 0 || size_t(choice) >= choices.size() || mark.count >= mark.answers.size())
                return false;
            pc = choices[choice].result;
            mark.answers[mark.count++] = u8(choice);
            choices.clear();
        } else if (choice != -1)
            return false;
        while (pc != script->end) {
            auto &row = script->rows.at(pc);
            pc = row.next;
            if (row.line.empty())
                continue;
            text = row.line;
            choices = row.menu;
            ++mark.page;
            return true;
        }
        ended = true;
        return false;
    }
    bool restore(const Script &s, const string &, const Bookmark &saved) {
        if (!saved.page || saved.page > s.rows.size() || saved.count > saved.answers.size())
            return false;
        script = &s;
        while (mark.page < saved.page) {
            if (!choices.empty() && mark.count >= saved.count)
                return false;
            if (!step(choices.empty() ? -1 : int(saved.answers[mark.count])))
                return false;
        }
        return saved.count == mark.count;
    }
};
struct Runtime : Reader<Machine, Script> {
    Runtime() : Reader("digitalworks") {}
    bool locate(ocha_session env, Entry &script) {
        auto pac = path + "/" + entry;
        auto n = fileSize(pac);
        if (lower(entry).ends_with(".bin")) {
            if (n > 16u << 20)
                return false;
            script = {pac, 0, u32(n)};
            return true;
        }
        string pair = lower(entry.substr(0, entry.size() - 3)) + "hed", hed;
        char name[1025];
        auto list = ocha_list_files(env, ".hed");
        while (ocha_next_path(&list, name, sizeof(name)) > 0)
            if (lower(name) == pair) {
                if (!hed.empty() || !ocha_valid_path(name))
                    return false;
                hed = path + "/" + name;
            }
        if (hed.empty())
            return false;
        auto size = fileSize(hed);
        if (size % 32 != 16 || n > 0xffffffffu)
            return false;
        auto f = ocha::runtime::openBinary(hed.c_str(), "rb");
        if (!f)
            return false;
        ocha::pack::MountedPack pack;
        bool ok = ocha::pack::mountDigitalWorksHed(f, size, n, pack);
        fclose(f);
        if (!ok)
            return false;
        for (auto &m : pack.entries)
            if (lower(m.name) == "tak.bin") {
                if (script.size || !m.size || m.size > 16u << 20)
                    return false;
                script = {pac, u32(m.offset), u32(m.size)};
            }
        return script.size != 0;
    }
    int onParse(ocha_session env) {
        stop();
        path = ocha_data_dir(env);
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        Entry script{};
        if (!locate(env, script))
            return ocha_index_only(env, "需要 PPAC 同名 HED 与唯一 TAK.BIN");
        if (!arc.parse(script.read()))
            return ocha_index_only(env, "TAK 指令、文本边界或跳转目标不支持");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "Digital Works TAK");
        return OCHA_READY;
    }
};
} // namespace digitalworks
