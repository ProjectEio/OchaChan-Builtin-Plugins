#pragma once
#include "presentation.hpp"
namespace xuse {
struct Early : Presentation {
    const Episode *part = nullptr;
    u32 line = 0;
    string wipe;
    bool reverseWipe = false;
    bool backdrop(int id, int color = 0) {
        if (id)
            return background(0, id, 0, 0);
        if (color != 0 && color != 1)
            return false;
        scene.setBackground("");
        scene.clearColor = color ? 0xffffffff : 0xff000000;
        return true;
    }
    bool transition(int id, int ms, u32 mode) {
        if (!duration(ms) || mode > 0x1ff || mode == 0x100 || !backdrop(id))
            return false;
        if (mode && !asset("mask", mode & 255, wipe))
            return false;
        reverseWipe = mode & 0x100;
        scene.fadeMs = ms;
        return pause(ms, 1);
    }
    int selection = 0;
    vector<pair<const Episode *, u32>> returns;
    bool enter(u32 id, bool sub = false) {
        auto it = game->episodes.find(id);
        if (it == game->episodes.end() || it->second.code.empty())
            return false;
        if (sub) {
            if (returns.size() >= 128)
                return false;
            returns.emplace_back(part, line);
        }
        part = &it->second;
        line = 0;
        return true;
    }
    bool branch(const Episode::Cmd &cmd) {
        u32 k = cmd.op;
        bool remote = k >= 0x3c;
        if (remote)
            k -= 11;
        int a = cmd.lo() < 0 ? selection : globals[cmd.lo()];
        int b = cmd.hi();
        bool go = false;
        switch (k) {
        case 0x31:
            go = true;
            break;
        case 0x32:
            go = selection == b;
            break;
        case 0x34:
            go = a == b;
            break;
        case 0x35:
            go = a != b;
            break;
        case 0x36:
            go = a < b;
            break;
        case 0x37:
            go = a > b;
            break;
        default:
            return false;
        }
        if (!go)
            return true;
        if (remote)
            return enter(cmd.mode);
        if (cmd.mode >= part->labels.size())
            return false;
        line = part->labels[cmd.mode];
        return true;
    }
    bool record() {
        const auto &e = *part;
        if (line >= e.code.size())
            return false;
        u32 pc = line++;
        auto &cmd = e.code[pc];
        u32 k = cmd.op;
        int a = cmd.lo(), b = cmd.hi();
        if ((k >= 0x31 && k <= 0x37) || (k >= 0x3c && k <= 0x42))
            return branch(cmd);
        if (e.voices.contains(pc)) {
            auto id = e.voices.at(pc);
            if (!sound("bv", int(id), scene.voice))
                return false;
            if (k == 0x1c)
                return true;
        }
        if (e.pages.contains(pc)) {
            text = e.pages.at(pc);
            window = true;
            return true;
        }
        if (e.menus.contains(pc)) {
            int n = 1;
            for (auto &s : e.menus.at(pc))
                choices.push_back({s, n++});
            return true;
        }
        switch (k) {
        case 5:
            ended = true;
            return true;
        case 6:
            return backdrop(a, b);
        case 9: {
            if (e.extended) {
                auto &p = e.effects.at(pc);
                a = p[0];
                b = p[1];
                if (p[2])
                    return false;
            }
            return transition(a, b, cmd.mode);
        }
        case 0xa:
        case 0xb: {
            int ms = e.extended ? b : a;
            if (!duration(ms))
                return false;
            if (k == 0xa) {
                scene.setBackground("");
                scene.clearColor = 0xff000000;
            }
            scene.fadeMs = ms;
            return pause(ms, 1);
        }
        case 0x18:
            return sound("bm", a, scene.music);
        case 0x19:
            ramps[0] = cmd.mode == 65535 ? 0 : int(cmd.mode);
            scene.music.clear();
            return true;
        case 0x1a:
            return sound("k", a, scene.effect);
        case 0x1b:
            scene.stopEffect = true;
            scene.effect.clear();
            return true;
        case 0x21:
            window = false;
            return true;
        case 0x22:
            return pause(int(cmd.value), 1);
        case 0x24:
            if (!e.captions.contains(pc))
                return false;
            caption = e.captions.at(pc);
            return true;
        case 0x25:
        case 0x26:
        case 0x27: {
            if (cmd.mode == 65535)
                return false;
            int v = a < 0 ? b : globals[a];
            auto &flag = globals[cmd.mode];
            if (k == 0x27)
                flag = int32_t(u32(flag) + u32(v));
            else
                flag = v;
            return true;
        }
        case 0x6b:
            if (!e.extended || cmd.mode != 65535 || cmd.value > 0xffffff)
                return false;
            scene.setBackground("");
            scene.clearColor = 0xff000000u | cmd.value;
            return true;
        case 0x6c: {
            if (!e.extended || cmd.mode)
                return false;
            auto &p = e.effects.at(pc);
            if (p[1] || p[4])
                return false;
            return transition(p[0], p[3], p[2]);
        }
        case 0x55:
            return e.extended && enter(cmd.value, true);
        case 0x5d:
            if (!e.extended || returns.empty())
                return false;
            part = returns.back().first;
            line = returns.back().second;
            returns.pop_back();
            return true;
        default:
            return false;
        }
    }
    bool advance() {
        resetPage();
        wipe.clear();
        reverseWipe = false;
        for (int op = 0; op < 262144 && !ended; ++op) {
            auto current = part;
            auto pc = line;
            if (!part || ++steps > 5000000 || !record()) {
                auto reason = issue.empty() ? string("指令或参数不受支持") : issue;
                issue = "CD " + to_string(current ? current->number : 0) + "+" + to_string(pc * 8) +
                        " " + reason;
                return false;
            }
            if (!text.empty() || timer || !choices.empty())
                return true;
        }
        return false;
    }
};
struct Player : Early {
    Bookmark mark{};
    bool visit(u32 pc, bool menu = false) {
        if (!game || pc >= game->pages.size())
            return false;
        const auto &page = game->pages[pc];
        if (menu && page.links.empty())
            return false;
        mark.page = pc * 2 + (menu ? 2 : 1);
        text = menu ? string{} : page.text;
        choices = menu ? page.links : vector<Choice>{};
        return true;
    }
    bool page(int choice) {
        if (!choices.empty())
            return size_t(choice) < choices.size() && visit(choices[choice].result);
        if (choice != -1)
            return false;
        if (mark.page) {
            auto current = (mark.page - 1) / 2;
            auto &here = game->pages[current];
            if (!here.links.empty())
                return visit(current, true);
            if (here.terminal) {
                ended = true;
                return false;
            }
        }
        return visit((mark.page + 1) / 2);
    }
    bool step(int choice = -1) {
        if (ended || !game || !issue.empty())
            return false;
        if (!game->pages.empty())
            return page(choice);
        if (mark.page >= 131072)
            return false;
        if (!choices.empty()) {
            if (size_t(choice) >= choices.size() || mark.count >= mark.answers.size())
                return false;
            selection = choices[choice].result;
            mark.answers[mark.count++] = u8(choice);
            choices.clear();
        } else if (choice != -1)
            return false;
        if (!(part ? advance() : play()))
            return false;
        ++mark.page;
        return true;
    }
    bool restore(const Library &p, const string &, const Bookmark &m) {
        game = &p;
        if (!p.pages.empty())
            return m.page && !m.count && visit((m.page - 1) / 2, (m.page & 1) == 0);
        if (!m.valid(131072))
            return false;
        if (!p.episodes.empty()) {
            if (!enter(0))
                return false;
        } else {
            if (!p.modules.contains(p.boot) || !begin(p, p.modules.at(p.boot), p.start))
                return false;
        }
        return m.replayChoices(*this);
    }
};
} // namespace xuse
