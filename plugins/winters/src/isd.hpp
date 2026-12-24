#pragma once
#include "assets.hpp"

namespace winters {
using Values = array<int32_t, 512>;

inline Values packValues(const Program &program, const Variables &vars) {
    Values values{};
    for (size_t i = 0; i < program.globals.size(); ++i)
        values[i] = int32_t(Machine::read(vars, program.globals[i]));
    return values;
}
inline Variables unpackValues(const Program &program, const Values &values) {
    Variables vars;
    for (size_t i = 0; i < program.globals.size(); ++i)
        if (values[i])
            vars.emplace(program.globals[i], values[i]);
    return vars;
}
struct Mark : Bookmark {
    u32 initialized = 0, chapter = 0;
    Values initial{};
    Mark() = default;
    explicit Mark(u32 n) { page = n; }
};
struct Player {
    static constexpr int width = 800, height = 600;
    const Program *game = nullptr;
    Machine run;
    Scene scene;
    Mark mark;
    vector<Choice> choices;
    string text, film;
    struct Effect {
        string key;
        bool loop = false, dirty = false;
    };
    array<Effect, 4> effects;
    unsigned timer = 0;
    bool ended = false, allowAdvance = true, keyWait = false;
    string background, actor;

    void commit() {
        scene.background = background;
        scene.clearColor = 0xff000000u;
        scene.remove(0);
        if (!actor.empty()) {
            auto &sprite = scene.sprites[0];
            sprite.file = actor;
            sprite.x = width * .5f;
            sprite.y = height;
            sprite.centered = true;
        }
        scene.fadeMs = 250;
    }
    bool page() {
        if (mark.page >= 131072)
            return false;
        ++mark.page;
        return true;
    }
    bool step(int answer = -1) {
        if (!game || ended)
            return false;
        if (!choices.empty()) {
            if (mark.count >= mark.answers.size() || !run.choose(answer))
                return false;
            mark.answers[mark.count++] = u8(answer);
            choices.clear();
        } else if (answer != -1)
            return false;
        text.clear();
        film.clear();
        scene.voice.clear();
        scene.fadeMs = timer = 0;
        keyWait = false;
        allowAdvance = true;
        for (auto &effect : effects)
            effect.dirty = false;
        for (size_t n = 0; n < 300000; ++n) {
            auto state = run.tick();
            if (state == Signal::Finish || state == Signal::Invalid) {
                ended = state == Signal::Finish;
                return false;
            }
            const auto &u = run.source();
            auto &cmd = run.instruction();
            const auto pos = run.at.pc;
            switch (state) {
            case Signal::Dialogue:
                text = u.messages.at(cmd.a);
                replace(text.begin(), text.end(), '\t', ' ');
                if (cmd.b != 65535)
                    scene.voice = u.media.at(pos);
                return page();
            case Signal::Choice:
                choices = run.options->answers;
                return page();
            case Signal::Delay:
                timer = cmd.a;
                allowAdvance = cmd.b != 0;
                return page();
            case Signal::Input:
                keyWait = true;
                return page();
            default:
                break;
            }
            switch (cmd.op) {
            case 0x10:
                background = u.media.at(pos);
                break;
            case 0x11:
                actor = u.media.at(pos);
                break;
            case 0x19:
                film = u.media.at(pos);
                timer = game->movies.at(film).ms;
                return page();
            case 0x20:
                commit();
                break;
            case 0x30:
                scene.music = u.media.at(pos);
                break;
            case 0x31: {
                auto &fx = effects[cmd.b];
                fx = {u.media.at(pos), cmd.c != 0, true};
                break;
            }
            case 0x88:
                if (cmd.a == 444)
                    scene.voice.clear();
                break;
            }
        }
        return false;
    }
    bool restore(const Program &p, const string &, const Mark &saved) {
        if (!saved.valid(131072) || saved.initialized > 1 ||
            (saved.chapter && !p.unlocked(saved.chapter)))
            return false;
        game = &p;
        run.begin(p, saved.chapter);
        mark.chapter = saved.chapter;
        mark.initialized = 1;
        mark.initial = saved.initialized ? saved.initial : packValues(p, p.profile);
        run.global = unpackValues(p, mark.initial);
        if (!saved.replayChoices(*this))
            return false;
        if (saved.initialized)
            run.changed.clear();
        for (auto &effect : effects) {
            if (!effect.loop && !effect.dirty)
                effect.key.clear();
            effect.dirty = true;
        }
        return true;
    }
    bool update(Program &p) {
        if (mark.chapter || run.changed.empty())
            return false;
        for (auto id : run.changed)
            Machine::write(p.profile, id, Machine::read(run.global, id));
        run.changed.clear();
        return true;
    }
};
} // namespace winters
