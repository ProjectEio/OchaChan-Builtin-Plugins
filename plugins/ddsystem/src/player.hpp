#pragma once
#include "runtime/reader.hpp"
#include "package.hpp"

namespace ddsystem {
using namespace ocha::playback;

// DDWu 05.15 has absolute big-endian 24-bit addresses. Only the text
// operands use little-endian UTF-16. The dispatch table indexes print calls.
struct Stream {
    const Bytes &data;
    size_t p, end;
    bool valid = true;
    u32 read(unsigned n) {
        if (!valid || p > end || n > end - p) {
            valid = false;
            return 0;
        }
        u32 a = 0;
        while (n--)
            a = (a << 8) | data[p++];
        return a;
    }
    bool match(u32 v, unsigned n) { return read(n) == v && valid; }
    bool number(u32 &value) {
        if (!match(0xff02, 2))
            return false;
        auto t = read(1);
        if (t < 8)
            value = t;
        else if (t >= 13 && t <= 15)
            value = read(1u << (t - 13));
        else
            return false;
        return valid;
    }
    bool literal(string &text) {
        if (!match(0xff0180, 3))
            return false;
        while (p + 2 <= end && text.size() <= 8192) {
            u32 c = le16(data.data() + p);
            p += 2;
            if (!c)
                return true;
            if (c >= 0xd800 && c < 0xdc00) {
                if (p + 2 > end)
                    return false;
                auto d = le16(data.data() + p);
                if (d < 0xdc00 || d >= 0xe000)
                    return false;
                p += 2;
                c = 0x10000 + ((c - 0xd800) << 10) + d - 0xdc00;
            } else if (c >= 0xdc00 && c < 0xe000)
                return false;
            if (c == '\\') {
                if (p + 2 > end || le16(data.data() + p) != 'n')
                    return false;
                p += 2;
                text += '\n';
            } else if (c < 128)
                text += char(c);
            else {
                if (c > 65535) {
                    text += char(0xf0 | c >> 18);
                    text += char(0x80 | ((c >> 12) & 63));
                } else if (c >= 2048)
                    text += char(0xe0 | (c >> 12));
                else
                    text += char(0xc0 | (c >> 6));
                if (c >= 2048)
                    text += char(0x80 | ((c >> 6) & 63));
                text += char(0x80 | (c & 63));
            }
        }
        return false;
    }
};
struct Event {
    string line;
    vector<Choice> options;
    u32 next = 0, depth = 0;
};
struct Program : Resources {
    map<u32, Event> code;
    string error;
    static bool menu(Stream &s, Event &event) {
        u32 mode;
        if (!s.match(0xff020d0b, 4) || !s.number(mode) || !s.match(0xff00, 2))
            return false;
        for (;;) {
            if (!s.match(0x030d32, 3) || !s.match(0xff020d, 3))
                return false;
            auto op = s.read(1);
            if (op == 13)
                break;
            string label;
            u32 value;
            if (op != 12 || event.options.size() >= 12 || !s.literal(label) || label.empty() ||
                !s.number(value) || !s.match(0xff00, 2))
                return false;
            event.options.push_back({std::move(label), 0});
        }
        if (event.options.empty() || !s.match(0xff00, 2) || !s.match(0x2a10ff, 3) ||
            !s.match(u32(event.options.size()), 2))
            return false;
        for (auto &opt : event.options)
            opt.result = int(s.read(3));
        return s.valid;
    }
    bool parse(const Bytes &b) {
        if (b.size() < 35 || memcmp(b.data(), "DDWuHXB", 7))
            return false;
        Stream in{b, 8, b.size()};
        if (!in.match(u32(b.size()), 3) || !in.match(0, 1) || !in.match(0x515, 2))
            return false;
        in.p = 16;
        if (!in.match(0x261eff, 3) || !in.match(0x0054ff, 3))
            return false;
        u32 limit = in.read(3);
        if (limit <= in.p || limit + 10 > b.size())
            return false;
        Stream index{b, limit, b.size()};
        if (!index.match(0x2a10ff, 3))
            return false;
        u32 count = index.read(2), serial = 0;
        if (!count || limit + 10 + count * 3 != b.size())
            return false;
        in.end = limit;
        while (in.p < limit) {
            u32 pc = u32(in.p);
            error = "DDWu 未支持的指令或无效参数，偏移 " + to_string(pc);
            if (code.size() >= 50000)
                return false;
            auto &event = code[pc];
            auto op = in.read(1);
            if (op == 0x29) {
                event.next = in.read(3);
                if (!in.valid || !event.next)
                    return false;
                continue;
            }
            if (op == 0xff)
                continue;
            if (op != 3 || !in.match(13, 1))
                return false;
            auto call = in.read(1);
            if (call == 0x36) {
                string voice;
                u32 id, line, flags;
                if (serial >= count || !index.match(pc, 3) || !in.literal(event.line) ||
                    event.line.empty() || !in.literal(voice) || !voice.empty() || !in.number(id) ||
                    id != serial++ || !in.number(line) || !in.number(flags) || !in.match(0xff00, 2))
                    return false;
            } else if (call == 0x32) {
                if (!menu(in, event))
                    return false;
            } else
                return false;
            event.next = u32(in.p);
        }
        error = "DDWu 消息表、跳转地址或菜单深度无效";
        if (serial != count || !index.match(0x29000019, 4) || !index.match(255, 1))
            return false;
        for (auto it = code.rbegin(); it != code.rend(); ++it) {
            auto &[pc, row] = *it;
            if (row.options.empty()) {
                if (!row.next || row.next == limit)
                    continue;
                if (row.next <= pc || !code.contains(row.next))
                    return false;
                row.depth = code.at(row.next).depth;
            } else {
                for (auto &opt : row.options) {
                    if (u32(opt.result) < row.next || !code.contains(opt.result))
                        return false;
                    row.depth = max(row.depth, code.at(opt.result).depth + 1);
                }
                if (row.depth > 256)
                    return false;
            }
        }
        fingerprint = ocha::runtime::fnv1a(b.data(), u32(b.size()));
        error.clear();
        return true;
    }
};
struct Machine {
    static constexpr int width = 1280, height = 720;
    Scene scene;
    Bookmark mark;
    string text;
    vector<Choice> choices;
    const Program *file = nullptr;
    u32 pc = 25;
    bool ended = false;
    bool step(int picked = -1) {
        if (!file || ended)
            return false;
        if (!choices.empty()) {
            if (picked < 0 || size_t(picked) >= choices.size() || mark.count >= mark.answers.size())
                return false;
            pc = choices[picked].result;
            mark.answers[mark.count++] = u8(picked);
            choices.clear();
        } else if (picked != -1)
            return false;
        while (file->code.contains(pc)) {
            auto &e = file->code.at(pc);
            pc = e.next;
            if (e.line.empty() && e.options.empty())
                continue;
            text = e.line;
            choices = e.options;
            ++mark.page;
            return true;
        }
        ended = true;
        return false;
    }
    bool restore(const Program &p, const string &, const Bookmark &saved) {
        if (!saved.page || saved.page > p.code.size() || saved.count > saved.answers.size())
            return false;
        file = &p;
        while (mark.page < saved.page) {
            if (!choices.empty() && mark.count >= saved.count)
                return false;
            if (!step(choices.empty() ? -1 : int(saved.answers[mark.count])))
                return false;
        }
        return mark.count == saved.count;
    }
};
struct Runtime : Reader<Machine, Program> {
    Runtime() : Reader("ddsystem") {}
    static int index(ocha_session env);
    int onParse(ocha_session env) {
        stop();
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        path = ocha_data_dir(env);
        auto full = path + "/" + entry;
        auto n = fileSize(full);
        Entry script{};
        if (lower(entry).ends_with(".hxb")) {
            auto base = entry.substr(0, entry.rfind('/') + 1);
            auto list = ocha_list_files(env, ".hxb");
            char name[1025];
            while (ocha_next_path(&list, name, sizeof(name)) > 0)
                if (entry != name && string_view(name).starts_with(base))
                    return ocha_index_only(env, "DDWu 暂不支持多个场景");
            if (n > 0xffffff)
                return ocha_index_only(env, "DDWu HXB 过大");
            script = {full, 0, u32(n)};
        } else {
            ocha::pack::MountedPack pack;
            if (!ocha::pack::mountArchive<ocha::pack::mountDdSystemDdp2>(full.c_str(), pack))
                return index(env);
            auto header = Entry{full, 0, 48}.read();
            if (pack.entries.size() != 1 || header.size() != 48 || le(header.data() + 40) ||
                pack.entries[0].size > 0xffffff)
                return ocha_index_only(env, "需要单个未压缩的 DDP2 剧本");
            auto &part = pack.entries[0];
            script = {full, u32(part.offset), u32(part.size)};
        }
        if (!arc.parse(script.read()))
            return ocha_index_only(env, arc.error.empty() ? "需要明文 DDWu HXB 05.15"
                                                          : arc.error.c_str());
        Machine test;
        if (!test.restore(arc, entry, Bookmark{1}))
            return ocha_index_only(env, "DDWu 没有交互画面");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "DDSystem DDWu 05.15");
        return OCHA_READY;
    }
};
} // namespace ddsystem
