#pragma once
#include "package.hpp"
#include "archive_resources.hpp"
#include "runtime/reader.hpp"

namespace leaf {
using namespace ocha::playback;
struct Scenario {
    struct Section {
        u32 begin = 0, end = 0;
        bool contains(u32 p) const { return p >= begin && p < end; }
    };
    Bytes data;
    Section events, messages;
    bool init(Bytes raw) {
        if (raw.size() < 16)
            return false;
        data = std::move(raw);
        events.begin = le16(data.data());
        messages.begin = le16(data.data() + 2);
        events.end = events.begin + le16(data.data() + 4);
        messages.end = messages.begin + le16(data.data() + 6);
        return events.begin >= 8 && messages.begin >= 8 && events.end <= data.size() &&
               messages.end <= data.size() &&
               (events.end <= messages.begin || messages.end <= events.begin);
    }
    // Each section has its own base. Entry n occupies the (n+1)th word.
    u32 address(Section part, unsigned n) const {
        auto table = part.begin + 2 * (n + 1);
        if (table + 2 > part.end)
            return 0;
        u32 dst = part.begin + le16(data.data() + table);
        return dst >= table + 2 && part.contains(dst) ? dst : 0;
    }
    bool glyph(u32 &p, string &text) const {
        if (!messages.contains(p) || !messages.contains(p + 1) || data[p] < 128 ||
            text.size() > 8192)
            return false;
        auto s = utf8(string_view((const char *)data.data() + p, 2));
        if (s.find("\xef\xbf\xbd") != string::npos || s.find('\0') != string::npos)
            return false;
        text += s;
        p += 2;
        return true;
    }
    bool label(u8 id, string &text) const {
        auto p = address(messages, id);
        text.clear();
        while (messages.contains(p)) {
            if (data[p] == '$')
                return !text.empty();
            if (data[p] == 'r')
                ++p;
            else if (!glyph(p, text))
                return false;
        }
        return false;
    }
};
struct Novel : Resources {
    map<unsigned, Scenario> scripts;
    bool load() {
        u32 total = 0;
        for (unsigned i = 0; i <= 255; ++i) {
            string name = "scn" + to_string(1000 + i).substr(1) + ".dat";
            if (!files.count(name))
                continue;
            auto data = read(name, 192u << 10);
            total += u32(data.size());
            if (total > 16u << 20)
                return false;
            fingerprint =
                (fingerprint ^ ocha::runtime::fnv1a(data.data(), u32(data.size()))) * 16777619u;
            if (!scripts[i].init(std::move(data)))
                return false;
        }
        return scripts.count(0);
    }
};
struct Machine {
    static constexpr int width = 640, height = 400;
    Scene scene;
    vector<Choice> choices;
    Bookmark mark;
    string text;
    bool ended = false, clear = false;
    const Novel *novel = nullptr;
    const Scenario *unit = nullptr;
    u32 event = 0, message = 0, work = 0;
    array<u8, 256> flags{};
    bool call(unsigned id, unsigned index) {
        auto it = novel->scripts.find(id);
        if (it == novel->scripts.end())
            return false;
        unit = &it->second;
        event = unit->address(unit->events, index);
        return event != 0;
    }
    bool step(int answer = -1) {
        if (ended)
            return false;
        if (!choices.empty()) {
            if (answer < 0 || size_t(answer) >= choices.size() || mark.count >= mark.answers.size())
                return false;
            mark.answers[mark.count++] = u8(answer);
            event = u32(choices[answer].result);
            choices.clear();
            text.clear();
        } else if (answer != -1)
            return false;
        if (clear)
            text.clear();
        clear = false;
        while (++work <= 250000 && mark.page < 50000 && text.size() <= 8192) {
            const auto &data = unit->data;
            if (message) {
                if (!unit->messages.contains(message))
                    return false;
                u8 c = data[message];
                if (c >= 128) {
                    if (!unit->glyph(message, text))
                        return false;
                    continue;
                }
                ++message;
                if (c == '$')
                    message = 0;
                else if (c == 'r')
                    text += '\n';
                else if (c == 'k' || c == 'K' || c == 'p') {
                    if (text.empty())
                        return false;
                    clear = c == 'p';
                    ++mark.page;
                    return true;
                } else
                    return false;
                continue;
            }
            if (!unit->events.contains(event))
                return false;
            auto op = data[event++];
            if (op == 0) {
                ended = true;
                return false;
            }
            if (op == 0x54) {
                if (!unit->events.contains(event))
                    return false;
                message = unit->address(unit->messages, data[event++]);
                if (!message)
                    return false;
                continue;
            }
            if (!unit->events.contains(event + 1))
                return false;
            u8 x = data[event++], y = data[event++];
            switch (op) {
            case 4:
                if (!call(x, y))
                    return false;
                break;
            case 5: {
                if (!y || y > 16 || !unit->label(x, text) ||
                    !unit->events.contains(event + 2 * y - 1))
                    return false;
                auto base = event + 2 * y;
                for (unsigned i = 0; i < y; ++i) {
                    string label;
                    u32 dst = base + data[event + 1];
                    if (!unit->label(data[event], label) || !unit->events.contains(dst))
                        return false;
                    choices.push_back({label, int(dst)});
                    event += 2;
                }
                ++mark.page;
                return true;
            }
            case 0x3d:
            case 0x3e: {
                if (!unit->events.contains(event))
                    return false;
                auto skip = data[event++];
                if ((flags[x] == y) == (op == 0x3d))
                    event += skip;
                break;
            }
            case 0x47:
                flags[x] = y;
                break;
            case 0x48:
                flags[x] += y;
                break;
            default:
                return false;
            }
        }
        return false;
    }
    bool restore(const Novel &files, const string &, const Bookmark &saved) {
        novel = &files;
        if (!saved.page || saved.page > 50000 || saved.count > saved.answers.size() || !call(0, 1))
            return false;
        while (mark.page < saved.page) {
            int pick = -1;
            if (!choices.empty()) {
                if (mark.count == saved.count)
                    return false;
                pick = saved.answers[mark.count];
            }
            if (!step(pick))
                return false;
        }
        return mark.count == saved.count;
    }
    bool check(u32 &remaining) {
        while (!ended) {
            if (!remaining)
                return false;
            if (choices.empty()) {
                auto before = work;
                auto next = step();
                if (work - before > remaining)
                    return false;
                remaining -= work - before;
                if (!next)
                    return ended;
            } else {
                if (mark.count >= 64)
                    return false;
                for (size_t i = 0; i < choices.size(); ++i) {
                    Machine route = *this;
                    if (!route.step(int(i)) && !route.ended)
                        return false;
                    if (route.work - work > remaining)
                        return false;
                    remaining -= route.work - work;
                    if (!route.check(remaining))
                        return false;
                }
                return true;
            }
        }
        return true;
    }
};
struct Runtime : Reader<Machine, Novel> {
    Runtime() : Reader("leaf") {}
    int onParse(ocha_session env) {
        stop();
        auto name = string(ocha_get(env, OCHA_FIELD_ENTRY));
        if (!ocha_valid_path(name.c_str()))
            return OCHA_API_ERROR;
        path = ocha_data_dir(env);
        if (lower(name).ends_with(".dat")) {
            auto root = name.substr(0, name.rfind('/') + 1);
            auto list = ocha_list_files(env, ".dat");
            char item[1025];
            while (ocha_next_path(&list, item, sizeof(item)) > 0) {
                if (!ocha_valid_path(item) || !string_view(item).starts_with(root))
                    continue;
                auto key = resourceName(item + root.size());
                if (key.size() == 10 && key.starts_with("scn"))
                    registerLooseAsset(arc, key, path + "/" + item);
            }
        } else if (!readArchiveResources<ocha::pack::mountLeafKcap>(arc, path + "/" + name))
            return ocha_index_only(env, "需要独立 SCN 场景或未压缩的 KCAP 成员");
        if (!arc.load())
            return ocha_index_only(env, "SCN000.dat 不存在，或事件与消息分区无效");
        entry = "scn000.dat";
        Machine check;
        u32 remaining = 1000000;
        if (!check.restore(arc, entry, Bookmark{1}) || !check.check(remaining))
            return ocha_index_only(env, "SCN 事件或消息未支持、分支目标缺失或执行超限");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "Leaf SCN");
        return OCHA_READY;
    }
};
} // namespace leaf
