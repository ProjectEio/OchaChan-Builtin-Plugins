#pragma once
#include "registers.hpp"

namespace cherry {
struct Region {
    int x = 0, y = 0, width = 0, height = 0, normalX = 0, normalY = 0, focusX = 0, focusY = 0;
    bool fits(int w, int h) const {
        return width > 0 && height > 0 && x >= 0 && y >= 0 && int64_t(x) + width <= 800 &&
               int64_t(y) + height <= 600 && normalX >= 0 && normalY >= 0 && focusX >= 0 &&
               focusY >= 0 && int64_t(max(normalX, focusX)) + width <= w &&
               int64_t(max(normalY, focusY)) + height <= h;
    }
};
struct Player : Registers {
    static constexpr int width = 1280, height = 720;
    Scene scene;
    Bookmark mark;
    vector<Choice> choices;
    vector<Region> regions;
    vector<string> branches;
    string text, atlas, movie;
    bool ended = false, shown = false, hasDialogue = false;
    u32 timer = 0, steps = 0, menu = 0;
    size_t textBytes = 0;
    int transition = 0, mouseX = 0, mouseY = 0;
    bool begin(const Script &p) {
        program = &p;
        return call(p.entry);
    }
    bool display() {
        if (text.empty() || (textBytes += text.size()) > 128u << 20)
            return false;
        shown = hasDialogue = true;
        return true;
    }
    bool version5(const Instruction &t) {
        if (t.op == 0x1ce) {
            for (size_t i = 0; i < t.args.size(); i += 2) {
                string caption, to;
                if (!stringValue(t.args[i], caption) || !stringValue(t.args[i + 1], to))
                    return false;
                choices.push_back({caption, int(branches.size())});
                branches.push_back(std::move(to));
            }
            shown = true;
            return true;
        }
        if (t.op == 0x1b4) {
            string face;
            if (!stringValue(t.args.front(), face))
                return false;
            if (face.empty()) {
                scene.remove(0);
                return true;
            }
            if (!program->graphic(face))
                return false;
            auto &icon = scene.sprites[0];
            icon.file = face;
            icon.x = 40;
            icon.y = 304;
            icon.width = icon.height = 160;
            return true;
        }
        if (t.op == 0x1a9) {
            if (!stringValue(t.args[1], text) || !stringValue(t.args[2], scene.voice) ||
                !program->sound(scene.voice))
                return false;
        } else
            for (auto &arg : t.args) {
                if (arg.kind == Skip)
                    continue;
                string line;
                if (!stringValue(arg, line))
                    return false;
                if (!line.empty()) {
                    if (!text.empty())
                        text += '\n';
                    text += line;
                }
            }
        return display();
    }
    bool choice(const Instruction &t) {
        auto &a = t.args;
        if (t.op == 0x49 || t.op == 0x70) {
            if (menu || !choices.empty() || !regions.empty())
                return false;
            menu = t.op;
            return true;
        }
        if (t.op == 0x4b) {
            if (menu != 0x49 || a.size() != 3 || a[1].kind != Label || choices.size() >= 64)
                return false;
            string caption;
            if (!stringValue(a[0], caption) || caption.empty())
                return false;
            choices.push_back({caption, int(a[1].data)});
            return true;
        }
        if (t.op == 0x4a || t.op == 0x71) {
            if (t.op == 0x4a) {
                if (menu != 0x49 || choices.empty())
                    return false;
                menu = 0;
                shown = true;
            } else {
                if (menu != 0x70 || regions.empty())
                    return false;
                menu = 0x71;
            }
            return true;
        }
        if (t.op == 0x72) {
            if (menu != 0x71 || a.size() != 1 || !number(a[0], transition))
                return false;
            menu = 0;
            shown = true;
            return true;
        }
        if (menu != 0x70)
            return false;
        if (t.op == 0x73)
            return a.size() == 1 && stringValue(a[0], atlas) && program->graphic(atlas);
        if (t.op == 0x74)
            return a.size() == 2 && number(a[0], mouseX) && number(a[1], mouseY);
        if (t.op != 0x75 || a.size() != 11 || a[9].kind != Label || a[10].kind != Skip ||
            choices.size() >= 64 || atlas.empty())
            return false;
        array<int, 9> v{};
        for (int j = 0; j < 9; ++j)
            if (!number(a[j], v[j]))
                return false;
        Region r{v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8]};
        auto [w, h] = program->pictures.at(atlas);
        if (v[0] != 2 || !r.fits(w, h))
            return false;
        regions.push_back(r);
        choices.push_back(
            {"", int(a[9].data), 160 + r.x * 1.2f, r.y * 1.2f, r.width * 1.2f, r.height * 1.2f});
        return true;
    }
    bool media(const Instruction &t) {
        auto &a = t.args;
        string key;
        int value = 0;
        switch (t.op) {
        case 0x0e:
            if (a.size() != 1 || !number(a[0], value) || u32(value) > 3600000)
                return false;
            timer = u32(value);
            shown = timer != 0;
            return true;
        case 0x30:
            if (a.size() != 5 || !stringValue(a[0], key) ||
                any_of(a.begin() + 1, a.end(), [](auto &v) { return v.kind != Skip; }))
                return false;
            key = resourceName(key);
            if (key.ends_with(".mpg") || key.ends_with(".m1v")) {
                if (!program->film(key))
                    return false;
                movie = key;
                timer = program->films.at(key);
                shown = true;
                return true;
            }
            if (!program->graphic(key))
                return false;
            scene.background = key;
            return true;
        case 0x35: {
            if (a.size() != 5 || !number(a[0], value) || u32(value) > 2 ||
                !stringValue(a[1], key) ||
                any_of(a.begin() + 2, a.end(), [](auto &v) { return v.kind != Skip; }) ||
                !program->graphic(key))
                return false;
            auto [w, h] = program->pictures.at(key);
            auto &actor = scene.sprites[value];
            actor.file = key;
            actor.width = w * 1.2f;
            actor.height = h * 1.2f;
            actor.x = 640.f + 240.f * (value - 1) - actor.width * .5f;
            actor.y = 720.f - actor.height;
            return true;
        }
        case 0x36:
            if (a.size() != 1 || !number(a[0], value) || u32(value) > 2)
                return false;
            scene.remove(value);
            return true;
        case 0x38:
            if (a.size() != 1 || !number(a[0], value) || u32(value) > 255)
                return false;
            transition = value;
            if (transition) {
                scene.fadeMs = 320;
                shown = true;
                timer = scene.fadeMs;
            }
            return true;
        case 0x61:
        case 0x64:
            if (a.size() != (t.op == 0x61 ? 2 : 3) || !stringValue(a[0], key) ||
                !program->sound(key))
                return false;
            if (a[1].kind != Skip && (!number(a[1], value) || value != 0))
                return false;
            if (t.op == 0x61)
                scene.music = key;
            else {
                if (a[2].kind != Skip && (!number(a[2], value) || value != 1))
                    return false;
                scene.effect = key;
                scene.stopEffect = false;
            }
            return true;
        case 0x62:
            if (a.size() != 1 || (a.front().kind != Skip && !number(a.front(), value)))
                return false;
            scene.music.clear();
            return true;
        case 0x65:
            if (a.size() != 1 || a.front().kind != Skip)
                return false;
            scene.effect.clear();
            scene.stopEffect = true;
            return true;
        default:
            return false;
        }
    }
    bool execute() {
        auto &f = stack.back();
        if (f.pc == f.unit->code.size() && f.unit->version == 5) {
            stack.pop_back();
            return true;
        }
        if (f.pc >= f.unit->code.size())
            return false;
        auto &t = f.unit->code[f.pc++];
        if (f.unit->version == 5)
            return version5(t);
        auto &a = t.args;
        switch (t.op) {
        case 0:
        case 0x42:
            if (t.flags == 6 || !a.empty() || menu)
                return false;
            stack.pop_back();
            return true;
        case 0x16:
        case 0x17:
            return store(t);
        case 0x20:
            if (a.empty() || !stringValue(a[0], text))
                return false;
            if (a.size() == 2 && (!stringValue(a[1], scene.voice) || !program->sound(scene.voice)))
                return false;
            return display();
        case 0x40:
        case 0x41: {
            string target;
            return a.size() == 1 && stringValue(a[0], target) && call(target, t.op == 0x40);
        }
        case 0x43:
        case 0x44: {
            bool jump = true;
            if (t.op == 0x44) {
                if (a.size() != 3 || !compare(a[0], a[1], jump))
                    return false;
            } else if (a.size() != 1)
                return false;
            if (a.back().kind != Label)
                return false;
            if (jump)
                f.pc = a.back().data;
            return true;
        }
        case 0x49:
        case 0x4a:
        case 0x4b:
        case 0x70:
        case 0x71:
        case 0x72:
        case 0x73:
        case 0x74:
        case 0x75:
            return choice(t);
        case 0x50:
            return condition(t);
        case 0x51:
        case 0x52:
            f.pc = t.finish;
            return true;
        case 0x53:
            return true;
        default:
            return media(t);
        }
    }
    bool step(int answer = -1) {
        if (!program || ended || mark.page >= 65536 || !issue.empty())
            return false;
        if (choices.empty()) {
            if (answer != -1)
                return false;
        } else {
            if (size_t(answer) >= choices.size() || stack.empty() ||
                mark.count >= mark.answers.size())
                return false;
            mark.answers[mark.count++] = u8(answer);
            if (branches.empty())
                stack.back().pc = choices[answer].result;
            else if (!call(branches.at(answer), true))
                return false;
            regions.clear();
            choices.clear();
            branches.clear();
        }
        text.clear();
        movie.clear();
        timer = 0;
        shown = false;
        scene.voice.clear();
        scene.effect.clear();
        scene.stopEffect = false;
        scene.fadeMs = 0;
        auto before = steps;
        while (!stack.empty()) {
            auto &f = stack.back();
            u32 at = f.pc, op = at < f.unit->code.size() ? f.unit->code[at].op : 0;
            if (++steps > 4000000 || steps - before > 262144)
                return fail("单页或剧本执行超限");
            if (!execute()) {
                if (!program->issue.empty())
                    return fail(program->issue);
                char msg[96];
                snprintf(msg, sizeof msg, "GsWin 指令 %04X 无效或未实现，序号 %u", op, at);
                return fail(msg);
            }
            if (shown) {
                if (menu)
                    return fail("选择块未结束");
                ++mark.page;
                return true;
            }
        }
        ended = !menu;
        return false;
    }
    bool restore(const Script &p, const string &, const Bookmark &saved) {
        if (!saved.valid(65536))
            return false;
        *this = Player{};
        return begin(p) && saved.replayChoices(*this);
    }
    static bool validate(const Script &p) {
        Player init;
        if (!init.begin(p))
            return p.fail(init.issue);
        vector<pair<Player, int>> pending;
        pending.emplace_back(std::move(init), -1);
        size_t work = 0, menus = 0;
        while (!pending.empty()) {
            auto [vm, key] = std::move(pending.back());
            pending.pop_back();
            for (;;) {
                auto before = vm.steps;
                bool visible = vm.step(key);
                key = -1;
                if ((work += vm.steps - before) > 12000000)
                    return p.fail("GsWin 分支超限");
                if (!visible) {
                    if (!vm.ended || !vm.hasDialogue)
                        return p.fail(vm.issue.empty() ? "没有到达有效剧情" : vm.issue);
                    break;
                }
                if (!vm.choices.empty()) {
                    if (++menus > 4096 || pending.size() + vm.choices.size() > 512)
                        return p.fail("GsWin 选项超限");
                    for (int n = int(vm.choices.size()) - 1; n >= 0; --n)
                        pending.emplace_back(vm, n);
                    break;
                }
            }
        }
        return true;
    }
};
} // namespace cherry
