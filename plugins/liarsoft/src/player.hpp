#pragma once
#include "package.hpp"
#include "runtime/reader.hpp"

namespace liarsoft {
using namespace ocha::playback;
struct Action {
    u32 op = 0, next = 0, depth = 0;
    string line;
    vector<Choice> menu;
};
struct Gsc : Resources {
    map<u32, Action> code;
    string error;
    bool compile(const Bytes &b) {
        // Modern GSC has separate bytecode, string offsets, string bytes,
        // data offsets, 16-bit data and two named-entry tables.
        if (b.size() < 36 || le(b.data()) != b.size() || le(b.data() + 4) != 36)
            return false;
        u32 h[9];
        for (int i = 0; i < 9; ++i)
            h[i] = le(b.data() + 4 * i);
        if (!h[2] || !h[3] || !h[4] || h[3] % 4 || h[3] > 400000 || h[5] % 4 || h[7] % 4 ||
            36ull + h[2] + h[3] + h[4] + h[5] + 2ull * h[6] + 2ull * h[7] + h[8] != b.size())
            return false;
        auto start = b.data() + 36, offsets = start + h[2], strings = offsets + h[3];
        vector<string> pool;
        size_t decoded = 0, copied = 0;
        for (u32 p = 0; p < h[3]; p += 4) {
            u32 offset = le(offsets + p);
            if (offset >= h[4])
                return false;
            auto s = (const char *)strings + offset;
            auto end = (const char *)memchr(s, 0, min<u32>(8192, h[4] - offset));
            if (!end || (decoded += end - s) > 16u << 20)
                return false;
            pool.push_back(utf8(string_view(s, end - s)));
        }
        auto append = [&](string &out, u32 id) {
            if (id >= pool.size() || (copied += pool[id].size()) > 32u << 20 ||
                pool[id].find("\xef\xbf\xbd") != string::npos)
                return false;
            auto &s = pool[id];
            for (size_t i = 0; i < s.size(); ++i) {
                if (s[i] == '^') {
                    if (++i == s.size() || s[i] != 'n')
                        return false;
                    out += '\n';
                } else
                    out += s[i];
            }
            return out.size() <= 8192;
        };
        for (u32 pc = 0; pc < h[2];) {
            error = "GSC 指令未支持或参数错误，偏移 " + to_string(pc);
            if (h[2] - pc < 2 || code.size() >= 50000)
                return false;
            auto &row = code[pc];
            auto p = start + pc;
            row.op = le16(p);
            auto zero = [](const u8 *p, size_t n) {
                return all_of(p, p + n, [](u8 c) { return !c; });
            };
            switch (row.op) {
            case 8:
                pc += 2;
                break;
            case 5:
                if (h[2] - pc < 6)
                    return false;
                row.next = le(p + 2);
                pc += 6;
                continue;
            case 0x53:
                if (h[2] - pc < 6 || le(p + 2))
                    return false;
                pc += 6;
                break;
            case 0x51: {
                if (h[2] - pc < 30 || !zero(p + 2, 16) || le(p + 26))
                    return false;
                u32 speaker = le(p + 18), body = le(p + 22);
                if (speaker) {
                    if (!append(row.line, speaker))
                        return false;
                    if (!row.line.empty())
                        row.line += '\n';
                }
                if (!append(row.line, body))
                    return false;
                pc += 30;
                while (h[2] - pc >= 2 && le16(start + pc) == 0x52) {
                    auto extra = start + pc;
                    if (h[2] - pc < 26 || !zero(extra + 2, 16) || le(extra + 22) ||
                        !append(row.line, le(extra + 18)))
                        return false;
                    pc += 26;
                }
                if (row.line.empty())
                    return false;
                break;
            }
            case 0x0e: {
                // Five code-relative targets, followed by five caption indexes.
                if (h[2] - pc < 60 || !zero(p + 48, 12))
                    return false;
                auto n = le16(p + 2);
                if (!n || n > 5 || (le(p + 4) && !append(row.line, le(p + 4))))
                    return false;
                for (u32 i = 0; i < n; ++i) {
                    string label;
                    u32 target = le(p + 8 + 4 * i);
                    if (target >= h[2] || !append(label, le(p + 28 + 4 * i)) || label.empty())
                        return false;
                    row.menu.push_back({std::move(label), int(target)});
                }
                pc += 60;
                break;
            }
            default:
                return false;
            }
            row.next = pc;
        }
        // The supported control flow is acyclic. Check all menu destinations,
        // including skipped branches, before the first frame is exposed.
        error = "GSC 分支不完整、存在回跳或菜单过深";
        for (auto it = code.rbegin(); it != code.rend(); ++it) {
            auto &[pc, row] = *it;
            if (row.op == 8)
                continue;
            auto link = [&](u32 dest) {
                if (dest <= pc || !code.contains(dest))
                    return false;
                row.depth = max(row.depth, code.at(dest).depth + u32(!row.menu.empty()));
                return row.depth <= 256;
            };
            if (row.menu.empty()) {
                if (!link(row.next))
                    return false;
            } else
                for (auto &choice : row.menu)
                    if (!link(u32(choice.result)))
                        return false;
        }
        fingerprint = ocha::runtime::fnv1a(b.data(), u32(b.size()));
        error.clear();
        return true;
    }
};
struct Machine {
    static constexpr int width = 800, height = 600;
    const Gsc *book = nullptr;
    u32 pc = 0;
    Scene scene;
    Bookmark mark;
    string text;
    vector<Choice> choices;
    bool ended = false;
    bool step(int answer = -1) {
        if (!book || ended)
            return false;
        if (!choices.empty()) {
            if (answer < 0 || size_t(answer) >= choices.size() || mark.count >= mark.answers.size())
                return false;
            mark.answers[mark.count++] = u8(answer);
            pc = u32(choices[answer].result);
            choices.clear();
        } else if (answer != -1)
            return false;
        while (book->code.contains(pc)) {
            auto &action = book->code.at(pc);
            pc = action.next;
            if (action.op == 8) {
                ended = true;
                return false;
            }
            if (action.op == 5)
                continue;
            if (action.op == 0x53) {
                text.clear();
                continue;
            }
            text = action.line;
            choices = action.menu;
            ++mark.page;
            return true;
        }
        return false;
    }
    bool restore(const Gsc &file, const string &, const Bookmark &saved) {
        if (!saved.page || saved.page > file.code.size() || saved.count > saved.answers.size())
            return false;
        book = &file;
        while (mark.page < saved.page) {
            if (!choices.empty() && mark.count >= saved.count)
                return false;
            if (!step(choices.empty() ? -1 : int(saved.answers[mark.count])))
                return false;
        }
        return mark.count == saved.count;
    }
};
struct Runtime : Reader<Machine, Gsc> {
    Runtime() : Reader("liarsoft") {}
    int onParse(ocha_session env) {
        stop();
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        path = ocha_data_dir(env);
        auto folder = entry.substr(0, entry.rfind('/') + 1);
        bool loose = lower(entry).ends_with(".gsc");
        auto list = ocha_list_files(env, loose ? ".gsc" : ".xfl");
        char item[1025];
        Entry script{};
        u32 packages = 0;
        while (ocha_next_path(&list, item, sizeof(item)) > 0) {
            string rel = item;
            if (rel.substr(0, rel.rfind('/') + 1) != folder)
                continue;
            auto full = path + "/" + rel;
            if (loose) {
                if (entry != rel)
                    return ocha_index_only(env, "暂不支持多文件 GSC 工程");
                auto n = fileSize(full);
                if (n > 16u << 20)
                    return ocha_index_only(env, "GSC 文件过大");
                script = {full, 0, u32(n)};
            } else {
                ocha::pack::MountedPack pack;
                if (++packages > 128 ||
                    !ocha::pack::mountArchive<ocha::pack::mountLiarXfl>(full.c_str(), pack))
                    return ocha_index_only(env, "Liar-soft XFL 目录无效");
                for (auto &part : pack.entries) {
                    if (!lower(part.name).ends_with(".gsc"))
                        continue;
                    if (script.size || !part.size || part.offset > UINT32_MAX ||
                        part.size > 16u << 20)
                        return ocha_index_only(env, "需要一个完整的 XFL 内 GSC 剧本");
                    script = {full, u32(part.offset), u32(part.size)};
                }
            }
        }
        if (!script.size || !arc.compile(script.read()))
            return ocha_index_only(env,
                                   arc.error.empty() ? "需要单个现代 GSC 剧本" : arc.error.c_str());
        Machine check;
        if (!check.restore(arc, entry, Bookmark{1}))
            return ocha_index_only(env, "GSC 未到达交互");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "Liar-soft GSC");
        return OCHA_READY;
    }
};
} // namespace liarsoft
