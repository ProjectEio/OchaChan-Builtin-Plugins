#pragma once
#include "dsf.hpp"

namespace flyingshine {
struct Player {
    static constexpr int width = 640, height = 480;
    const Program *program = nullptr;
    Scene scene;
    Bookmark mark;
    vector<Choice> choices;
    string text;
    bool ended = false, append = false, window = true, shown = false;
    map<string, int> vars;
    size_t pc = 0;
    vector<size_t> calls;
    map<int, Sprite> layers;
    u32 cycles = 0;
    void begin(const Program &p) {
        program = &p;
        vars = p.variables;
        scene.clearColor = 0xff000000;
    }
    bool step(int answer = -1) {
        if (!program || ended || mark.page >= 131072)
            return false;
        if (!choices.empty()) {
            if (size_t(answer) >= choices.size() || mark.count >= mark.answers.size())
                return false;
            mark.answers[mark.count++] = u8(answer);
            vars["$b"] = choices[answer].result;
            choices.clear();
        } else if (answer != -1)
            return false;
        scene.effect.clear();
        scene.voice.clear();
        scene.stopEffect = false;
        if (!append)
            text.clear();
        for (int budget = 0; budget < 32768 && ++cycles <= 524288; ++budget) {
            if (pc >= program->code.size())
                return false;
            const auto &ins = program->code[pc++];
            switch (ins.op) {
            case Op::Page:
            case Op::Line:
                if (!window || text.size() + ins.name.size() + 1 > 8192)
                    return false;
                if (append)
                    text += '\n';
                text += ins.name;
                append = ins.op == Op::Line;
                shown = true;
                ++mark.page;
                return true;
            case Op::Choice:
                if (!window || append)
                    return false;
                for (auto &line : ins.options)
                    choices.push_back({line, int(choices.size()) + 1});
                ++mark.page;
                return true;
            case Op::Assign:
                vars[ins.name] = ins.a;
                break;
            case Op::Add:
            case Op::Subtract: {
                int64_t v = vars.at(ins.name);
                v += ins.op == Op::Add ? int64_t(ins.a) : -int64_t(ins.a);
                if (v < INT32_MIN || v > INT32_MAX)
                    return false;
                vars[ins.name] = int(v);
                break;
            }
            case Op::Conditional: {
                int v = vars.at(ins.name);
                const bool result[] = {v == ins.a, v != ins.a, v > ins.a,
                                       v < ins.a,  v >= ins.a, v <= ins.a};
                if (result[ins.b])
                    pc = ins.target;
                break;
            }
            case Op::Call:
                if (calls.size() >= 64 || ins.target >= program->code.size())
                    return false;
                calls.push_back(pc);
                [[fallthrough]];
            case Op::Jump:
            case Op::File:
                if (ins.target >= program->code.size())
                    return false;
                pc = ins.target;
                break;
            case Op::Return:
                if (calls.empty()) {
                    ended = !append;
                    return false;
                }
                pc = calls.back();
                calls.pop_back();
                break;
            case Op::Close:
                window = false;
                layers.clear();
                scene.sprites.clear();
                break;
            case Op::Window:
                window = true;
                break;
            case Op::Graphic:
                layers[ins.a].file = ins.name;
                if (scene.sprites.contains(ins.a))
                    scene.sprites[ins.a] = layers[ins.a];
                break;
            case Op::Position: {
                auto &layer = layers[ins.a];
                layer.x = float(ins.b);
                layer.y = float(ins.c);
                if (scene.sprites.contains(ins.a))
                    scene.sprites[ins.a] = layer;
                break;
            }
            case Op::Visible:
                if (ins.b) {
                    if (layers[ins.a].file.empty())
                        return false;
                    scene.sprites[ins.a] = layers[ins.a];
                } else
                    scene.remove(ins.a);
                break;
            case Op::Audio:
                if (ins.a == 0)
                    scene.voice = ins.name;
                else if (ins.b == 0)
                    scene.music = ins.name;
                else
                    scene.effect = ins.name;
                break;
            case Op::Stop:
                if (ins.a == 0)
                    scene.voice.clear();
                else {
                    scene.music.clear();
                    scene.effect.clear();
                    scene.stopEffect = true;
                }
                break;
            }
        }
        return false;
    }
    bool restore(const Program &p, const string &, const Bookmark &save) {
        if (!save.page || save.page > 131072 || save.count > save.answers.size())
            return false;
        begin(p);
        while (mark.page < save.page) {
            if (!choices.empty() && mark.count >= save.count)
                return false;
            if (!step(choices.empty() ? -1 : save.answers[mark.count]))
                return false;
        }
        return mark.count == save.count;
    }
    static bool validate(const Program &p) {
        Player initial;
        initial.begin(p);
        vector<pair<Player, int>> work;
        work.emplace_back(std::move(initial), -1);
        size_t cost = 0, branches = 0;
        while (!work.empty()) {
            auto [state, answer] = std::move(work.back());
            work.pop_back();
            const auto previous = state.cycles;
            for (;;) {
                bool page = state.step(answer);
                answer = -1;
                if (cost + state.cycles - previous > 1048576)
                    return false;
                if (!page) {
                    if (!state.ended || !state.shown)
                        return false;
                    break;
                }
                if (!state.choices.empty()) {
                    if (++branches > 2048 || work.size() + state.choices.size() > 128 ||
                        (work.size() + state.choices.size()) * state.vars.size() > 65536)
                        return false;
                    for (size_t i = 0; i < state.choices.size(); ++i)
                        work.emplace_back(state, int(i));
                    break;
                }
            }
            cost += state.cycles - previous;
        }
        return true;
    }
};
} // namespace flyingshine
