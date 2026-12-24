#pragma once
#include "view.hpp"
namespace caramel {
struct Audio {
    string name;
    unsigned change = 0;
    bool loop = false, fade = false;
    Tween gain = 1;
    void start(const string &id, unsigned number, bool repeat) {
        name = id;
        change = number;
        gain = 1;
        loop = repeat;
        fade = false;
    }
    void stop(int ms) {
        gain.set(0, ms);
        fade = true;
        if (!ms)
            name.clear();
    }
    void elapse(int ms) {
        gain.advance(ms);
        if (fade && !gain.time)
            name.clear();
    }
};
struct Player : Flow {
    static constexpr float width = 800, height = 600;
    Scene scene;
    View view;
    string text;
    const Line *message = nullptr;
    array<Audio, 6> audio{};
    unsigned serial = 0;
    string musicAfter;
    bool autoText = false, hasText = false;
    int delay = 0, dwell = 0;
    int duration() const {
        int remaining = view.remaining();
        for (auto &a : audio)
            remaining = max(remaining, a.gain.time);
        return remaining;
    }
    bool pause() {
        if (++mark.page > 100000)
            return fail("页数超过上限");
        return true;
    }
    bool sound(const Instruction &in) {
        auto &name = in.names[0];
        auto &n = in.arg;
        switch (in.op) {
        case Op::FadeMusic:
            if (n[0] < 0)
                return false;
            audio[0].stop(n[0]);
            musicAfter.clear();
            return true;
        case Op::FadeSound:
            if (n[0] < 0 || n[0] > 2 || n[1] < 0)
                return false;
            audio[2 + n[0]].stop(n[1]);
            return true;
        default:
            break;
        }
        if (!game->audio(name))
            return false;
        switch (in.op) {
        case Op::Music:
            if (n[1] < -1 || n[1] > 1 || n[2] != -1)
                return false;
            audio[0].start(name, ++serial, n[1] != 0);
            musicAfter.clear();
            return true;
        case Op::NextMusic:
            if (audio[0].name.empty())
                return false;
            musicAfter = name;
            audio[0].loop = false;
            return true;
        case Op::Voice:
            audio[1].start(name, ++serial, false);
            return true;
        case Op::Sound:
            if (n[1] < -1 || n[1] > 2 || n[2] < -1 || n[2] > 1)
                return false;
            audio[n[1] < 0 ? 5 : 2 + n[1]].start(name, ++serial, n[2] == 1);
            return true;
        case Op::Cue:
            if (n[1] < -1 || n[1] > 2)
                return false;
            audio[n[1] < 0 ? 5 : 2 + n[1]].start(name, ++serial, false);
            return true;
        default:
            return false;
        }
    }
    bool step(int answer = -1) {
        if (!game || ended || !error.empty() || !choose(answer))
            return false;
        int passed = delay;
        if (mark.page && !delay) {
            if (mark.manual >= mark.times.size())
                return fail("对话时间记录超出容量");
            auto elapsed = uint16_t(clamp(dwell, 0, 262140) / 4);
            mark.times[mark.manual++] = elapsed;
            passed = int(elapsed) * 4;
        }
        view.advance(passed);
        for (auto &a : audio)
            a.elapse(passed);
        dwell = delay = 0;
        if (message)
            audio[1].start({}, ++serial, false);
        text.clear();
        message = nullptr;
        for (unsigned i = 0; i < 50000; ++i) {
            auto in = next();
            if (!in)
                return false;
            auto &n = in->arg;
            switch (in->op) {
            case Op::Choice:
                return pause();
            case Op::Message: {
                message = &game->type.prepared.at({unit->file, at});
                text = message->speaker + message->plain;
                hasText = true;
                if (autoText)
                    delay = clamp(int(message->plain.size()) * 22, 1500, 9000);
                return pause();
            }
            case Op::ClearText:
                text.clear();
                message = nullptr;
                break;
            case Op::Auto:
                if (n[0] != 0 && n[0] != 1)
                    return fail("自动播放参数错误");
                autoText = n[0];
                break;
            case Op::Wait:
            case Op::Delay:
                delay = uint16_t(n[0]);
                break;
            case Op::Voice:
            case Op::Music:
            case Op::NextMusic:
            case Op::FadeMusic:
            case Op::Sound:
            case Op::FadeSound:
            case Op::Cue:
                if (!sound(*in))
                    return fail("音频参数或资源无效 " + in->names[0]);
                break;
            default:
                if (!view.command(*game, *in, delay))
                    return fail("图层指令无效 " + to_string(unsigned(in->op)) + " " + in->names[0]);
            }
            if (delay)
                return pause();
        }
        return fail("连续执行指令过多");
    }
    bool restore(Program &g, const string &, const Record &saved) {
        if (!saved.page || saved.page > 100000 || saved.manual > saved.times.size() ||
            saved.count > saved.answers.size())
            return false;
        *this = {};
        if (!begin(g))
            return false;
        while (mark.page < saved.page) {
            if (!choices.empty() && mark.count >= saved.count)
                return false;
            if (mark.page && !delay) {
                if (mark.manual >= saved.manual)
                    return false;
                dwell = saved.times[mark.manual] * 4;
            }
            if (!step(choices.empty() ? -1 : saved.answers[mark.count]))
                return false;
        }
        return mark.manual == saved.manual && mark.count == saved.count;
    }
    static bool verify(Program &g) {
        Player start;
        if (!start.begin(g))
            return g.fail("没有有效的启动剧本");
        vector<pair<Player, int>> work;
        work.emplace_back(std::move(start), -1);
        uint64_t budget = 12000000;
        while (!work.empty()) {
            auto [vm, pick] = std::move(work.back());
            work.pop_back();
            while (!vm.ended) {
                u64 before = vm.executed;
                bool next = vm.step(pick);
                if (vm.executed - before > budget)
                    return g.fail("剧本执行量过大");
                budget -= vm.executed - before;
                if (!next) {
                    if (!vm.ended) {
                        if (g.error.empty())
                            g.error = vm.error;
                        return false;
                    }
                    if (!vm.hasText)
                        return g.fail("路线没有可读正文");
                    break;
                }
                vm.dwell = 1500;
                pick = -1;
                if (!vm.choices.empty()) {
                    if (work.size() + vm.choices.size() > 128)
                        return g.fail("未完成的选择层数过多");
                    for (size_t i = 1; i < vm.choices.size(); i++)
                        work.emplace_back(vm, int(i));
                    pick = 0;
                }
            }
        }
        return true;
    }
};
} // namespace caramel
