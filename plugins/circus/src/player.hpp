#pragma once
#include "runtime/reader.hpp"
#include "package.hpp"
#include <bitset>

namespace circus {
using namespace ocha::playback;

// Original ADV_TXT uses LF followed by CR, including after the history words.
// The byte following each #ADR declaration is the actual destination.
// Format reference: CrySirror/crates/crysirror-circus/src/{advtxt,dc1_story}.rs
struct Records {
    string_view data;
    size_t p = 0;
    int op = -1;
    string_view arg;
    bool next() {
        if (p >= data.size())
            return false;
        op = u8(data[p++]);
        auto end = data.find("\n\r", p);
        if (end == string::npos || end - p >= 1023)
            return false;
        arg = data.substr(p, end - p);
        p = end + 2;
        return true;
    }
    u32 word(int at) const { return le(reinterpret_cast<const u8 *>(arg.data() + at)); }
    bool text(string &out) const {
        auto s = arg;
        if (s.ends_with('\0'))
            s.remove_suffix(1);
        if (s.empty() || s.size() % 2 || s.size() > 254 || s.find('\0') != string::npos)
            return false;
        string bytes;
        for (size_t j = 0; j < s.size(); j += 2) {
            bytes += s[j + 1];
            bytes += s[j];
        }
        out = utf8(bytes);
        return out.find("\xef\xbf\xbd") == string::npos && out.find('@') == string::npos;
    }
};
struct Node {
    int op;
    string text;
    vector<Choice> menu;
    u32 flag = 0, target = 0, depth = 0;
};
struct Program : Resources {
    vector<Node> code;
    bool parse(const Bytes &b) {
        if (b.size() < 17 || memcmp(b.data(), "#ADV_TXT", 8))
            return false;
        auto n = le(b.data() + 8);
        if (n > 1000 || 14 + n * 2 > b.size() || le16(b.data() + 12 + 2 * n) != 0x0d0a)
            return false;
        Records cur{{reinterpret_cast<const char *>(b.data()), b.size()}, 14 + 2 * n, -1, {}};
        map<u32, u32> labels;
        bool page = false;
        while (cur.p < b.size()) {
            if (!cur.next() || code.size() >= 50000)
                return false;
            if (cur.op == 1 && cur.arg.starts_with("#ADR")) {
                if (cur.arg.size() != 8 || cur.word(4) >= 200 ||
                    !labels.emplace(cur.word(4), u32(code.size())).second)
                    return false;
                continue;
            }
            Node r{cur.op, {}, {}};
            switch (r.op) {
            case 26:
            case 0: {
                if (cur.op == 26 && (!cur.text(r.text) || !cur.next()))
                    return false;
                u32 lines = 0;
                while (cur.op == 0) {
                    string t;
                    if (++lines > 25 || !cur.text(t) || !cur.next())
                        return false;
                    if (!r.text.empty())
                        r.text += '\n';
                    r.text += t;
                }
                if (!lines || cur.op != 4 || !cur.arg.empty())
                    return false;
                page = true;
                break;
            }
            case 76:
                if (!cur.arg.empty() || !cur.next() || cur.op != 0 || !cur.text(r.text))
                    return false;
                for (;;) {
                    if (!cur.next())
                        return false;
                    if (cur.op == 80 && cur.arg.empty())
                        break;
                    if (cur.op != 78 || cur.arg.size() != 4 || cur.word(0) >= 200 ||
                        r.menu.size() >= 12)
                        return false;
                    int label = int(cur.word(0));
                    string line;
                    if (!cur.next() || cur.op != 0 || !cur.text(line))
                        return false;
                    r.menu.push_back({std::move(line), label});
                }
                if (r.menu.empty())
                    return false;
                page = true;
                break;
            case 104:
            case 105:
            case 106:
                if (cur.arg.size() != (cur.op == 106 ? 12 : 8) || cur.word(0) >= 13 ||
                    cur.word(4) >= 99)
                    return false;
                r.flag = cur.word(0) * 99 + cur.word(4);
                if (cur.op == 106)
                    r.target = cur.word(8);
                break;
            case 23:
                if (cur.arg.size() != 4)
                    return false;
                r.target = cur.word(0);
                break;
            case 114:
            case 115:
                if (!cur.arg.empty())
                    return false;
                break;
            default:
                return false;
            }
            code.push_back(std::move(r));
        }
        if (!page || code.empty() || (code.back().op != 114 && code.back().op != 115))
            return false;
        for (auto [key, pos] : labels)
            if (pos >= code.size())
                return false;
        for (size_t i = code.size(); i-- > 0;) {
            auto &row = code[i];
            if (row.op >= 114)
                continue;
            if (row.op != 23 && row.op != 76)
                row.depth = code[i + 1].depth;
            auto resolve = [&](auto &label) {
                auto it = labels.find(u32(label));
                if (it == labels.end() || it->second <= i)
                    return false;
                label = it->second;
                row.depth = max(row.depth, code[it->second].depth);
                return true;
            };
            if ((row.op == 23 || row.op == 106) && !resolve(row.target))
                return false;
            for (auto &option : row.menu)
                if (!resolve(option.result))
                    return false;
            if (!row.menu.empty() && ++row.depth > 256)
                return false;
        }
        fingerprint = ocha::runtime::fnv1a(b.data(), u32(b.size()));
        return true;
    }
};
struct Machine {
    static constexpr int width = 800, height = 600;
    Scene scene;
    Bookmark mark;
    vector<Choice> choices;
    string text;
    bitset<13 * 99> flags;
    const Program *program = nullptr;
    size_t pc = 0;
    bool ended = false;
    bool step(int selected = -1) {
        if (!program || ended)
            return false;
        if (!choices.empty()) {
            if (selected < 0 || size_t(selected) >= choices.size() ||
                mark.count == mark.answers.size())
                return false;
            pc = choices[selected].result;
            mark.answers[mark.count++] = u8(selected);
            choices.clear();
        } else if (selected != -1)
            return false;
        while (pc < program->code.size()) {
            auto &r = program->code[pc++];
            switch (r.op) {
            case 104:
            case 105:
                flags[r.flag] = r.op == 104;
                break;
            case 106:
                if (flags[r.flag])
                    pc = r.target;
                break;
            case 23:
                pc = r.target;
                break;
            case 114:
            case 115:
                ended = true;
                return false;
            default:
                text = r.text;
                choices = r.menu;
                ++mark.page;
                return true;
            }
        }
        return false;
    }
    bool restore(const Program &script, const string &, const Bookmark &save) {
        if (!save.page || save.count > save.answers.size() || save.page > script.code.size())
            return false;
        program = &script;
        while (mark.page < save.page) {
            if (!choices.empty() && mark.count >= save.count)
                return false;
            if (!step(choices.empty() ? -1 : int(save.answers[mark.count])))
                return false;
        }
        return save.count == mark.count;
    }
};
struct Runtime : Reader<Machine, Program> {
    Runtime() : Reader("circus") {}
    int onParse(ocha_session env) {
        stop();
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        path = ocha_data_dir(env);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        auto base = entry.substr(0, entry.rfind('/') + 1);
        auto full = path + "/" + entry;
        Entry source{};
        if (lower(entry).ends_with(".pck")) {
            auto list = ocha_list_files(env, ".pck");
            char f[1025];
            string mes;
            while (ocha_next_path(&list, f, sizeof(f)) > 0) {
                if (lower(f) != lower(base + "mes.pck"))
                    continue;
                if (!mes.empty() || !ocha_valid_path(f))
                    return ocha_index_only(env, "Circus 的 mes.pck 不唯一");
                mes = path + "/" + f;
            }
            ocha::pack::MountedPack pack;
            if (mes.empty() || fileSize(mes) > 0xffffffffu ||
                !ocha::pack::mountArchive<ocha::pack::mountCircusPck>(mes.c_str(), pack) ||
                pack.entries.size() != 1 || pack.entries[0].size > 8u << 20)
                return ocha_index_only(env, "需要带有单个 ADV_TXT 场景的 mes.pck");
            const auto &member = pack.entries[0];
            source = {mes, u32(member.offset), u32(member.size)};
        } else {
            auto n = fileSize(full);
            if (n > 8u << 20)
                return ocha_index_only(env, "ADV_TXT 场景过大");
            source = {full, 0, u32(n)};
            for (auto ext : {".mes", ".adv", ".txt"}) {
                auto list = ocha_list_files(env, ext);
                char f[1025];
                while (ocha_next_path(&list, f, sizeof(f)) > 0) {
                    if (entry == f || !string_view(f).starts_with(base) || !ocha_valid_path(f))
                        continue;
                    auto head = Entry{path + "/" + f, 0, 8}.read();
                    if (head.size() == 8 && !memcmp(head.data(), "#ADV_TXT", 8))
                        return ocha_index_only(env, "多个 ADV_TXT 场景需要主控脚本");
                }
            }
        }
        Machine test;
        if (!arc.parse(source.read()) || !test.restore(arc, entry, Bookmark{1}))
            return ocha_index_only(env, "ADV_TXT 场景指令、行分隔符或标签不支持");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "Circus ADV_TXT");
        return OCHA_READY;
    }
};
} // namespace circus
