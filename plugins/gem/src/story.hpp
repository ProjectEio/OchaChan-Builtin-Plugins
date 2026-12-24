#pragma once
#include "code.hpp"

namespace gem {
struct Phrase {
    optional<string> text;
    Block commands;
};
struct Voice {
    int begin = 0, end = 0, volume = 100, length = 0, number = 0;
    string filename;
};
struct Timing {
    int index = 0, begin = 0, end = 0, start = 0, duration = 0, speed = 0;
};
struct Talk {
    string target, name;
    int flag = 0, multiplier = 0, delay = 0;
    map<int, Phrase> phrases;
    map<int, Voice> voices;
    vector<Timing> times;
};
struct Link {
    int number = -1;
    string condition;
};
struct Choice : Link {
    string text, script;
};
struct Line {
    int index = 0, type = 0, arg = 0;
    Block commands;
    string script;
};
struct Chapter {
    int number = 0, previous = -1;
    vector<Line> lines;
    map<int, Talk> talks;
    map<int, Link> transfers;
    map<int, map<int, Choice>> selections;
};

struct Story : Symbols {
    map<int, Chapter> chapters;
    map<int, int> order;
    unsigned lines = 0, phrases = 0, detached = 0, annotations = 0;
    Chapter *owner(const Field &id) {
        if (!identifier(id))
            return nullptr;
        auto it = chapters.find(id.value());
        return it == chapters.end() ? nullptr : &it->second;
    }
    Talk *talk(const Row &r) {
        auto chapter = owner(r[0]);
        if (!chapter || !identifier(r[1]))
            return nullptr;
        auto it = chapter->talks.find(r[1].value());
        return it == chapter->talks.end() ? nullptr : &it->second;
    }
    bool loadDialogue(Database &db) {
        if (!db.read("talk", 7, [&](int64_t, const Row &r) {
                auto ch = owner(r[0]);
                if (!ch || !identifier(r[1]) || !identifier(r[4]) || r[4].number > 2 ||
                    !numberOrNull(r[5]) || !numberOrNull(r[6]))
                    return false;
                auto [it, added] = ch->talks.try_emplace(r[1].value());
                if (!added)
                    return false;
                auto &t = it->second;
                t.flag = r[4].value();
                t.multiplier = r[5].value();
                t.delay = r[6].value();
                return t.delay >= 0 && t.delay <= 3600000 && t.multiplier >= 0 &&
                       t.multiplier <= 100000 && asString(r[2], t.target, true) &&
                       asString(r[3], t.name, true);
            }))
            return false;
        if (!db.read("talkText", 4, [&](int64_t, const Row &r) {
                auto t = talk(r);
                if (!t || !identifier(r[2]) || r[2].number >= 4096)
                    return false;
                auto &dest = t->phrases[r[2].value()].text;
                ++phrases;
                return !dest && asString(r[3], dest.emplace());
            }))
            return false;
        if (!db.read(
                "talkCode", 4,
                [&](int64_t, const Row &r) {
                    if (!owner(r[0]) || !identifier(r[1]) || !identifier(r[2]) ||
                        r[2].number >= 4096)
                        return false;
                    auto t = talk(r);
                    // Editor revisions can leave unreferenced code or voice rows. They
                    // must never append to an adjacent talk or create a phantom line.
                    if (!t) {
                        Block unused;
                        ++detached;
                        return parse(r[3], unused);
                    }
                    auto &block = t->phrases[r[2].value()].commands;
                    return block.empty() && parse(r[3], block);
                },
                false))
            return false;
        if (!db.read(
                "talkVoice", 9,
                [&](int64_t, const Row &r) {
                    if (!owner(r[0]) || !identifier(r[1]) || !identifier(r[2]) || !r[3].integer() ||
                        !r[4].integer() || !numberOrNull(r[5]) || !numberOrNull(r[6]) ||
                        !r[7].integer())
                        return false;
                    Voice v;
                    v.begin = r[3].value();
                    v.end = r[4].value();
                    v.volume = r[5].value(100);
                    v.length = r[6].value();
                    v.number = r[7].value();
                    if (v.begin < -1 || v.end < v.begin || v.end >= 4096 || v.volume < 0 ||
                        v.volume > 1000 || v.length < 0 || v.length > 3600000 ||
                        !asString(r[8], v.filename, true))
                        return false;
                    auto t = talk(r);
                    if (!t) {
                        ++detached;
                        return true;
                    }
                    return t->voices.emplace(r[2].value(), std::move(v)).second;
                },
                false))
            return false;
        return db.read(
            "talkTime", 8,
            [&](int64_t, const Row &r) {
                auto t = talk(r);
                if (!t)
                    return false;
                for (int i = 2; i < 8; i++)
                    if (!r[i].integer())
                        return false;
                Timing v{r[2].value(), r[3].value(), r[4].value(),
                         r[5].value(), r[6].value(), r[7].value()};
                if (!t->voices.contains(v.index) || v.begin < 0 || v.end < v.begin ||
                    v.end >= 4096 || v.start < -1 || v.start > 3600000 || v.duration < -1 ||
                    v.duration > 3600000 || v.speed < -1 || v.speed > 100000)
                    return false;
                t->times.push_back(v);
                return true;
            },
            false);
    }

    bool loadControl(Database &db) {
        if (!db.read(
                "next", 4,
                [&](int64_t, const Row &r) {
                    auto ch = owner(r[0]);
                    Link transfer;
                    if (!ch || !identifier(r[1]) || !numberOrNull(r[2]) ||
                        !asString(r[3], transfer.condition, true))
                        return false;
                    transfer.number = r[2].value(-1);
                    return ch->transfers.emplace(r[1].value(), std::move(transfer)).second;
                },
                false))
            return false;
        if (!db.read(
                "choice", 7,
                [&](int64_t, const Row &r) {
                    auto ch = owner(r[0]);
                    Choice option;
                    if (!ch || !identifier(r[1]) || !identifier(r[2]) || !numberOrNull(r[4]) ||
                        !asString(r[3], option.text) || !asString(r[5], option.script, true) ||
                        !asString(r[6], option.condition, true))
                        return false;
                    option.number = r[4].value(-1);
                    return ch->selections[r[1].value()]
                        .emplace(r[2].value(), std::move(option))
                        .second;
                },
                false))
            return false;
        map<const Chapter*,vector<int>> notes;
        if (!db.read("line", 4, [&](int64_t, const Row &r) {
                auto ch = owner(r[0]);
                if (!ch || !identifier(r[1]) || !identifier(r[2]) ||
                    lines+annotations>=500000)return false;
                if(r[2].value()==0){
                    // Authoring notes in the older database are attached
                    // to a real command by scene and line number.
                    if(!r[3].nil() && !r[3].text())return false;
                    notes[ch].push_back(r[1].value());
                    ++annotations;
                    return true;
                }
                ++lines;
                auto &l = ch->lines.emplace_back();
                l.index = r[1].value();
                l.type = r[2].value();
                l.arg = r[3].value(-1);
                switch (l.type) {
                case 1:
                    return ch->talks.contains(l.arg);
                case 2:
                    return parse(r[3], l.commands);
                case 3:
                case 4:
                    return asString(r[3], l.script) && !l.script.empty();
                case 5: {
                    auto it = ch->transfers.find(l.arg);
                    return it != ch->transfers.end() && order.contains(it->second.number);
                }
                case 6: {
                    auto it = ch->selections.find(l.arg);
                    if (it == ch->selections.end() || it->second.empty() || it->second.size() > 16)
                        return false;
                    for (auto &[id, opt] : it->second)
                        if (opt.text.empty() || !order.contains(opt.number))
                            return false;
                    return true;
                }
                default:
                    return false;
                }
            }))
            return false;
        for (auto &[id, ch] : chapters) {
            // The authoring tool allows several actions with the same line number.
            // Preserve rowid order inside such a group.
            stable_sort(ch.lines.begin(), ch.lines.end(),
                        [](const Line &a, const Line &b) { return a.index < b.index; });
            auto rows=notes.find(&ch);
            if(rows!=notes.end())for(int n:rows->second){
                auto at=lower_bound(ch.lines.begin(),ch.lines.end(),n,
                        [](const Line &l,int number){return l.index<number;});
                if(at==ch.lines.end() || at->index!=n)return fail("GEM 注释指向不存在的剧情行");
            }
        }
        return true;
    }
    bool loadStory(Database &db) {
        if (!atomTable(db) ||
            !db.read("scene", 5,
                     [&](int64_t key, const Row &r) {
                         int id = primary(key, r[0]);
                         if (id < 0 || !identifier(r[1]) || !numberOrNull(r[4]) ||
                             chapters.size() >= 32768 || !order.emplace(r[1].value(), id).second)
                             return false;
                         auto [it, ok] = chapters.try_emplace(id);
                         it->second.number = r[1].value();
                         it->second.previous = r[4].value(-1);
                         return ok;
                     }) ||
            !loadDialogue(db) || !loadControl(db))
            return fail(db.error);
        if (!order.contains(1) || chapters.at(order.at(1)).lines.empty())
            return fail("GEM 剧本缺少起始场景 1");
        return true;
    }
};
} // namespace gem
