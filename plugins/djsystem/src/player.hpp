#pragma once
#include "script.hpp"
#include <deque>
namespace djsystem {
enum class Stop { Begin, Delay, Text, Choice, End, Error };
struct Sound {
    string name;
    u32 event = 0;
    double since = 0;
    bool loop = false;
};
struct Mark {
    u32 pc = 0, count = 0;
    array<u8, 512> answers{};
    double elapsed = 0;
};
struct Layer {
    string asset, text;
    int x = 0, y = 0, z = 0, edge = 0, bottom = 0, size = 0, scroll = 0;
    bool visible = false, loaded = false;
    double since = 0;
    int fromX = 0, fromY = 0, opacity = 255, fromAlpha = 255, blind = 0;
    bool hide = false;
    void finish() {
        if (hide)
            visible = false;
        fromX = x;
        fromY = y;
        fromAlpha = opacity;
        hide = false;
        blind = 0;
    }
    void show(const Instruction &c) {
        x = c.x.value_or(x);
        y = c.y.value_or(y);
        z = c.z;
        opacity = 255;
        visible = loaded = true;
        finish();
    }
};
struct Player {
    const Program *game = nullptr;
    unsigned pc = 0, command = 0;
    int episode = 0, scene = 0;
    vector<int> values;
    set<int> unlocks;
    vector<Layer> layers;
    map<pair<int, int>, vector<unsigned>> queues;
    vector<unsigned> actions;
    size_t step = 0;
    unsigned serial = 0;
    map<int, Sound> sounds;
    static constexpr int Music = -2, Voice = -1;
    Stop stop = Stop::Begin;
    Mark mark;
    double time = 0, start = 0, until = 0;
    int window = 0, fromWindow = 0;
    string speaker, text, error;
    bool skippable = false;
    deque<string> history;
    void begin(const Program &p) {
        game = &p;
        values.resize(p.types.size());
        layers.resize(p.types.size());
    }
    bool fail(string reason) {
        stop = Stop::Error;
        error = "DJSYSTEM 指令 " + to_string(command + 1) + " " + reason;
        return false;
    }
    const Instruction &current() const { return game->code[command]; }
    void play(int index, string file, bool loop = false) {
        sounds[index] = {std::move(file), ++serial, time, loop};
    }
    void finish() {
        for (auto &l : layers)
            l.finish();
        fromWindow = window;
    }
    double fraction() const {
        return stop == Stop::Delay && until > start
                   ? clamp((time - start) / (until - start), 0., 1.)
                   : 1.;
    }
    bool wait(double ms, bool skip = true) {
        if (ms <= 0) {
            finish();
            return false;
        }
        start = time;
        until = start + ms;
        skippable = skip;
        stop = Stop::Delay;
        return true;
    }
    bool motion(const Instruction &c) {
        auto &l = layers[c.slot];
        if (l.asset.empty() || !l.loaded)
            return fail("对象未加载");
        if (c.motion == Motion::FadeOut) {
            if (!l.visible)
                return fail("不能淡出隐藏对象");
            l.opacity = 0;
            l.hide = true;
        } else {
            l.show(c);
            l.fromAlpha = 0;
            if (c.motion == Motion::Relative) {
                l.x += c.x2;
                l.y += c.y2;
            } else if (c.motion == Motion::Absolute) {
                l.x = c.x2;
                l.y = c.y2;
            }
        }
        return true;
    }
    bool next(int choice = -1) {
        if (stop == Stop::End || stop == Stop::Error)
            return false;
        if (stop == Stop::Choice) {
            if (choice < 0 || size_t(choice) >= current().targets.size() ||
                mark.count >= mark.answers.size())
                return fail("选择编号越界");
            pc = unsigned(current().targets[choice]);
            mark.answers[mark.count++] = u8(choice);
        } else if (choice != -1)
            return fail("此处没有选择项");
        if (stop == Stop::Delay) {
            time = max(time, until);
            finish();
        }
        if (stop == Stop::Text)
            sounds.erase(Voice);
        stop = Stop::Begin;
        for (unsigned guard = 0; guard < 500000; ++guard) {
            if (step < actions.size()) {
                command = actions[step++];
                if (!motion(current()))
                    return false;
                if (wait(current().duration))
                    return true;
                continue;
            }
            if (pc >= game->code.size())
                return fail("剧本越界");
            command = pc++;
            const auto &c = current();
            Layer *layer = c.slot >= 0 ? &layers[c.slot] : nullptr;
            switch (c.op) {
            case Op::SetImage:
            case Op::SetSound:
                layer->asset = c.data;
                layer->loaded = c.flag;
                break;
            case Op::Load:
                if (layer->asset.empty())
                    return fail("未设置对象数据");
                layer->loaded = true;
                break;
            case Op::SetText:
                layer->text = c.text;
                layer->size = c.number;
                layer->loaded = c.flag;
                layer->scroll = 0;
                break;
            case Op::Scene:
                scene = c.number;
                break;
            case Op::Episode:
                episode = c.number;
                break;
            case Op::SetVar:
                values[c.slot] = c.number;
                break;
            case Op::AddVar: {
                auto v = int64_t(values[c.slot]) + c.number;
                if (v < INT_MIN || v > INT_MAX)
                    return fail("变量运算越界");
                values[c.slot] = int(v);
                break;
            }
            case Op::Flag:
                unlocks.insert(c.number);
                break;
            case Op::Display:
            case Op::FadeIn:
            case Op::FadeInAt:
            case Op::FadeOut:
            case Op::Wipe: {
                auto &l = *layer;
                if (l.asset.empty() || (!l.loaded && !c.flag))
                    return fail("图层未载入");
                if (c.op == Op::Display || c.op == Op::FadeInAt)
                    l.show(c);
                if (c.op == Op::Display)
                    break;
                if (c.op == Op::Wipe || c.op == Op::FadeOut) {
                    if (!l.visible)
                        return fail("不能移除隐藏图层");
                    l.hide = true;
                    if (c.op == Op::Wipe)
                        l.blind = c.number;
                    else
                        l.opacity = 0;
                } else {
                    l.loaded = l.visible = true;
                    l.fromAlpha = 0;
                    l.opacity = 255;
                }
                if (wait(c.duration))
                    return true;
                break;
            }
            case Op::Hide:
                layer->visible = false;
                if (c.release)
                    layer->loaded = false;
                break;
            case Op::Queue:
                if (queues[{c.slot, c.group}].size() >= 1024)
                    return fail("动作队列过长");
                queues[{c.slot, c.group}].push_back(command);
                break;
            case Op::Run: {
                auto it = queues.find({c.slot, c.group});
                if (it == queues.end() || it->second.empty())
                    return fail("没有指定的对象动作");
                actions = std::move(it->second);
                queues.erase(it);
                step = 0;
                break;
            }
            case Op::ClearObjects:
                for (size_t i = 0; i < layers.size(); ++i)
                    if (game->types[i] == Kind::Object) {
                        auto &l = layers[i];
                        l.hide = true;
                        l.opacity = 0;
                        if (c.release)
                            l.loaded = false;
                    }
                if (wait(c.duration))
                    return true;
                break;
            case Op::Open:
            case Op::Close:
                window = c.op == Op::Open ? 255 : 0;
                if (window) {
                    speaker.clear();
                    text.clear();
                }
                if (wait(c.duration))
                    return true;
                break;
            case Op::Text:
                if (layer->text.empty())
                    return fail("文本区未初始化");
                layer->show(c);
                layer->edge = c.x2;
                layer->bottom = c.y2;
                break;
            case Op::Scroll:
                if (!layer->visible)
                    return fail("文本区不可见");
                layer->since = time;
                layer->scroll = c.duration;
                break;
            case Op::Say:
                if (!c.data.empty())
                    play(Voice, c.data);
                speaker = c.name;
                text = c.text;
                history.push_back((speaker.empty() ? "" : speaker + "\n") + text);
                if (history.size() > 128)
                    history.pop_front();
                start = time;
                stop = Stop::Text;
                mark.pc = pc;
                return true;
            case Op::Wave:
                if (layer->asset.empty() || (!layer->loaded && !c.release))
                    return fail("音效没有载入");
                layer->loaded = true;
                play(c.slot, layer->asset, c.flag);
                break;
            case Op::StopWave:
                sounds.erase(c.slot);
                if (c.release)
                    layer->loaded = false;
                break;
            case Op::Music:
                play(Music, c.data, c.flag);
                break;
            case Op::StopMusic:
                sounds.erase(Music);
                break;
            case Op::WaitMusic: {
                auto it = sounds.find(Music);
                if (it == sounds.end() || it->second.loop)
                    return fail("等待的音乐未播放或处于循环模式");
                if (wait(it->second.since + game->audio.at(it->second.name).duration() - time,
                         false))
                    return true;
                break;
            }
            case Op::Wait:
                if (wait(c.duration, c.flag))
                    return true;
                break;
            case Op::Select:
                start = time;
                stop = Stop::Choice;
                mark.pc = pc;
                return true;
            case Op::Jump:
                pc = unsigned(c.targets.front());
                break;
            case Op::File:
                break; // Unit order was linked from #FileChange, never directory order.
            case Op::End:
                sounds.clear();
                stop = Stop::End;
                return true;
            }
        }
        return fail("连续指令超限");
    }
    Mark save() const {
        auto data = mark;
        if (stop != Stop::Choice && stop != Stop::Text)
            data.pc = 0;
        data.elapsed = time;
        return data;
    }
    bool restore(const Program &p, const Mark &data) {
        if (!data.pc || data.pc > p.code.size() || data.count > data.answers.size() ||
            !isfinite(data.elapsed) || data.elapsed < 0 || data.elapsed > 1.e12)
            return false;
        begin(p);
        while (pc < data.pc) {
            int answer = -1;
            if (stop == Stop::Choice) {
                if (mark.count >= data.count)
                    return false;
                answer = data.answers[mark.count];
            }
            if (!next(answer) || stop == Stop::End)
                return false;
        }
        if ((stop != Stop::Text && stop != Stop::Choice) || pc != data.pc ||
            mark.count != data.count)
            return false;
        time = max(time, data.elapsed);
        return true;
    }
};

// Verify each choice using the same operations as playback. Work on one
// path at a time. The path is a sequence of option numbers, never a jump
// supplied by a save file.
inline bool verify(Program &p) {
    vector<vector<u8>> work(1);
    unsigned left = 1500000;
    while (!work.empty()) {
        auto path = std::move(work.back());
        work.pop_back();
        Player player;
        player.begin(p);
        bool page = false;
        while (player.stop != Stop::End) {
            if (!left--)
                return p.fail("DJSYSTEM 分支验证超限");
            int pick = -1;
            if (player.stop == Stop::Choice) {
                auto pos = player.mark.count;
                if (pos == path.size()) {
                    auto count = player.current().options.size();
                    if (pos >= 512 || work.size() + count > 8192)
                        return p.fail("DJSYSTEM 选项过多");
                    path.push_back(0);
                    for (size_t i = 1; i < count; ++i) {
                        work.push_back(path);
                        work.back().back() = u8(i);
                    }
                }
                pick = path[pos];
            }
            if (!player.next(pick))
                return p.fail(player.error);
            page |= player.stop == Stop::Text;
        }
        if (!page)
            return p.fail("DJSYSTEM 存在没有内容的剧本分支");
    }
    return true;
}
} // namespace djsystem
