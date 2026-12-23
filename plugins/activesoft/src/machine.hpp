#pragma once
#include "hgo.hpp"

namespace activesoft {
struct Player {
    static constexpr int width = 1280, height = 720;
    const Program *program = nullptr;
    Scene scene;
    Bookmark mark;
    string text;
    vector<Choice> choices;
    struct Frame {
        u32 pc, slot;
    };
    vector<Frame> calls;
    array<int32_t, 129> variables{};
    array<bool, 129> assigned{};
    bool hasValue = false;
    void setValue(u32 slot) {
        variables[slot] = value;
        assigned[slot] = true;
    }
    u32 pc = 0, cycles = 0;
    int32_t value = 0;
    bool ended = false;
    size_t bytes = 0;
    void begin(const Program &p) {
        program = &p;
        pc = p.start;
    }
    bool step(int select = -1) {
        if (!program || ended || mark.page >= 65536)
            return false;
        if (!choices.empty()) {
            if (size_t(select) >= choices.size() || mark.count >= mark.answers.size())
                return false;
            mark.answers[mark.count++] = u8(select);
            pc = u32(choices[select].result);
            choices.clear();
        } else if (select != -1)
            return false;
        text.clear();
        scene.voice.clear();
        scene.face.clear();
        scene.effect.clear();
        while (++cycles <= 262144) {
            auto current = pc;
            auto it = program->code.find(pc);
            if (it == program->code.end())
                return false;
            auto &op = it->second;
            pc = op.next;
            switch (op.kind) {
            case Kind::Integer:
                value = op.number;
                hasValue = true;
                if (op.slot)
                    setValue(op.slot);
                break;
            case Kind::Variable:
                if (!assigned[op.slot])
                    return false;
                value = variables[op.slot];
                hasValue = true;
                break;
            case Kind::Dispatch: {
                if (!hasValue)
                    return false;
                const auto &values = program->switches.at(current);
                auto found = values.find(value);
                if (found != values.end())
                    pc = found->second;
                break;
            }
            case Kind::Case:
            case Kind::EndSwitch:
                break;
            case Kind::Line:
                bytes += op.text.size();
                if (bytes > (32u << 20) || text.size() + op.text.size() + 1 > 16384)
                    return false;
                if (!text.empty())
                    text += '\n';
                text += op.text;
                break;
            case Kind::Background:
                scene.setBackground(op.text);
                break;
            case Kind::Portrait:
                scene.face = op.text;
                break;
            case Kind::Music:
                scene.music = op.text;
                break;
            case Kind::StopMusic:
                scene.music.clear();
                break;
            case Kind::Effect:
                if (!scene.effect.empty())
                    return false;
                scene.effect = op.text;
                break;
            case Kind::Voice:
                if (!scene.voice.empty())
                    return false;
                scene.voice = op.text;
                break;
            case Kind::Display:
                if (text.empty())
                    return false;
                ++mark.page;
                return true;
            case Kind::Menu:
                if (!text.empty() || !scene.voice.empty() || mark.count >= mark.answers.size())
                    return false;
                choices = op.links;
                ++mark.page;
                return true;
            case Kind::Jump:
                pc = op.target;
                break;
            case Kind::IfZero:
                if (!hasValue)
                    return false;
                if (!value)
                    pc = op.target;
                break;
            case Kind::Call:
                if (calls.size() >= 64)
                    return false;
                calls.push_back({pc, op.slot});
                hasValue = false;
                pc = op.target;
                break;
            case Kind::Return:
                if (calls.empty()) {
                    ended = text.empty() && scene.voice.empty();
                    return false;
                }
                if (calls.back().slot) {
                    if (!hasValue)
                        return false;
                    setValue(calls.back().slot);
                }
                pc = calls.back().pc;
                calls.pop_back();
                break;
            }
        }
        return false;
    }
    bool restore(const Program &p, const string &, const Bookmark &saved) {
        if (!saved.page || saved.page > 65536 || saved.count > saved.answers.size())
            return false;
        begin(p);
        while (mark.page < saved.page) {
            if (!choices.empty() && mark.count >= saved.count)
                return false;
            if (!step(choices.empty() ? -1 : saved.answers[mark.count]))
                return false;
        }
        return mark.count == saved.count;
    }
    // Follow every answer before letting the host start a game. A bad arm
    // cannot turn into an apparent ending after a player has chosen it.
    static bool validate(const Program &p) {
        vector<pair<Player, int>> pending;
        Player initial;
        initial.begin(p);
        pending.emplace_back(std::move(initial), -1);
        u32 steps = 0, branches = 0;
        size_t bytes = 0;
        while (!pending.empty()) {
            auto [state, choice] = std::move(pending.back());
            pending.pop_back();
            auto before = state.cycles;
            auto oldBytes = state.bytes;
            for (;;) {
                bool shown = state.step(choice);
                choice = -1;
                if (steps + state.cycles - before > 524288 ||
                    bytes + state.bytes - oldBytes > (64u << 20))
                    return false;
                if (!shown) {
                    if (!state.ended || !state.bytes)
                        return false;
                    break;
                }
                if (!state.choices.empty()) {
                    if (++branches > 1024 || pending.size() > 512)
                        return false;
                    for (int i = 0; i < int(state.choices.size()); ++i)
                        pending.emplace_back(state, i);
                    break;
                }
            }
            steps += state.cycles - before;
            bytes += state.bytes - oldBytes;
        }
        return true;
    }
};
} // namespace activesoft
