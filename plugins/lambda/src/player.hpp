#pragma once
#include "selection.hpp"

namespace lambda_cls {
struct Player {
    Program *game = nullptr;
    Scene scene;
    Bookmark mark;
    vector<Choice> choices;
    string text, speaker;
    float width = 800, height = 600;
    size_t at = 0;
    unsigned unit = 1;
    bool hasText = false, ended = false, compact = false, window = true, nameMode = false;
    int transition = -1, duration = 300, slots = 1, selected = 0;
    unsigned color = 0, alpha = 0, overlay = 0;
    int timer = 0;
    string error;
    const Selection *selection = nullptr;
    set<string> flags;
    void begin(Program &p) {
        game = &p;
        at = p.introduction.empty() ? 0 : 1;
    }
    bool snapshot() {
        hasText = hasText || (!text.empty() && window);
        return ++mark.page <= 250000 || fail("剧本页数超过上限");
    }
    bool fail(string why) {
        error = "Lambda " + why;
        return false;
    }
    void place(int index) {
        auto it = scene.sprites.find(index);
        if (it == scene.sprites.end())
            return;
        auto &a = it->second;
        auto &info = game->pictures.at(a.file).back();
        float offset = slots > 1 ? width * ((index + .5f) / slots - .5f) : 0;
        a.x = float(info.x) + offset;
        a.y = float(info.y);
        a.z = index == selected ? 100 : index;
    }
    void actor(int index, const string &key) {
        if (!game->pictures.at(key).back().width) {
            scene.remove(index);
            return;
        }
        scene.sprites[index].file = key;
        place(index);
    }
    void setBackground(const string &key) {
        auto &f = game->pictures.at(key).back();
        if (!f.width) {
            scene.background.clear();
            return;
        }
        scene.background = key;
        width = float(f.width);
        height = float(f.height);
    }
    bool binary() {
        for (unsigned limit = 0; limit < 250000; ++limit) {
            if (unit > game->opening.size()) {
                ended = true;
                return false;
            }
            auto &section = game->opening.at(unit);
            if (at >= section.size())
                return fail("CLS 入口没有返回指令");
            const auto &c = section[at++];
            switch (c.op) {
            case Op::Begin:
                window = true;
                break;
            case Op::End:
                break;
            case Op::Name:
                nameMode = true;
                break;
            case Op::EndName:
                nameMode = false;
                break;
            case Op::Text:
                if (nameMode)
                    speaker += c.value;
                else
                    text += c.value;
                break;
            case Op::NewLine:
                if (!text.empty() && !text.ends_with('\n'))
                    text += '\n';
                break;
            case Op::Page:
            case Op::EndCompact:
                if (c.op == Op::EndCompact)
                    compact = false;
                if (!text.empty()) {
                    if (!speaker.empty())
                        text = speaker + "\n" + text;
                    return snapshot();
                }
                break;
            case Op::Exit:
                ++unit;
                at = 0;
                if (unit > game->opening.size()) {
                    ended = true;
                    return false;
                }
                break;
            case Op::Window:
            case Op::Show:
                window = true;
                break;
            case Op::Hide:
            case Op::Close:
                window = false;
                break;
            case Op::Compact:
                compact = true;
                break;
            case Op::SkipStart:
                break;
            case Op::SkipEnd:
                break;
            case Op::Wait:
                timer = int((c.arg * 1000 + 59) / 60);
                if (timer)
                    return snapshot();
                break;
            case Op::Voice:
                scene.voice = c.value;
                break;
            case Op::Music:
                scene.music = c.value;
                break;
            case Op::Background:
                setBackground(c.value);
                break;
            case Op::Actor:
                actor(int(c.arg), c.value);
                break;
            case Op::Clear:
                scene.remove(int(c.arg));
                break;
            case Op::ActorCount:
                slots = max(1, int(c.arg));
                for (auto &[id, layer] : scene.sprites)
                    place(id);
                break;
            case Op::Focus:
                selected = int(c.arg);
                for (auto &[id, layer] : scene.sprites)
                    place(id);
                break;
            case Op::Duration:
                duration = int(c.arg);
                break;
            case Op::BeginChange:
                transition = int(c.arg);
                break;
            case Op::Commit:
                if (transition >= 0) {
                    if (!transition) {
                        scene.setBackground({});
                        scene.clearColor = 0xff000000u;
                    }
                    scene.fadeMs = timer = duration;
                    duration = 300;
                    transition = -1;
                    if (timer)
                        return snapshot();
                }
                break;
            case Op::Color:
                color = c.arg;
                break;
            case Op::Alpha:
                alpha = c.arg;
                break;
            case Op::Overlay:
                overlay = color | (alpha << 24);
                break;
            case Op::ClearOverlay:
                overlay = 0;
                break;
            }
        }
        return fail("CLS 连续指令过多");
    }
    bool message() {
        auto &lines = game->introduction;
        for (unsigned guard = 0; guard < 300000; ++guard) {
            if (at == lines.size()) {
                ended = true;
                return false;
            }
            if (auto it = game->exits.find(at); it != game->exits.end()) {
                at = it->second;
                continue;
            }
            if (auto it = game->selects.find(at); it != game->selects.end()) {
                const auto &group = it->second;
                if (!group.condition.empty()) {
                    auto dest = group.jump.find(flags.contains(group.condition) ? 1 : 0);
                    at = dest == group.jump.end() ? group.resume : dest->second;
                    continue;
                }
                selection = &group;
                for (auto &label : group.labels)
                    choices.push_back({label, int(choices.size())});
                return snapshot();
            }
            const auto &l = lines[at++];
            if (l.empty())
                continue;
            if (l[0] != '#') {
                size_t start = 0;
                if (l[0] == '[') {
                    start = l.find(']') + 1;
                    if (!start || start == l.size())
                        return fail("语音行无效");
                    scene.voice = lower(l.substr(1, start - 2));
                }
                text = l.substr(start);
                if (text.starts_with("NA") && text.size() > 4 && isdigit(u8(text[2])) &&
                    isdigit(u8(text[3])))
                    text.erase(0, 4);
                if (text.empty())
                    return fail("消息参数为空");
                window = true;
                return snapshot();
            }
            auto args = split(l);
            auto &op = args[0];
            auto value = args.size() > 1 ? args[1] : string();
            if (args.size() != 1 && op != "#BG" && op != "#CG" && op != "#CG0" && op != "#CG1" &&
                op != "#STM" && op != "#STL" && op != "#STR" && op != "#BGM" && op != "#SE" &&
                op != "#EVENT_FLAG_ON" && op != "#EVENT_FLAG_OFF" && op != "#FADE_SET" &&
                op != "#FADESET" && op != "#WAIT")
                return fail("MBT0 指令含无效参数 " + op);
            if (op == "#TYPE_OP_END" || op == "#TITLE") {
                if (op == "#TITLE") {
                    ended = true;
                    return false;
                }
                continue;
            }
            if (op == "#BG" || op == "#CG" || op == "#CG0")
                setBackground(game->resolved.at(at - 1));
            else if (op == "#CG1") {
                const auto &key = game->resolved.at(at - 1);
                const auto &frame = game->pictures.at(key).back();
                scene.remove(-1);
                if (frame.width) {
                    auto &layer = scene.sprites[-1];
                    layer.file = key;
                    layer.x = float(frame.x);
                    layer.y = float(frame.y);
                    layer.z = -1;
                }
            } else if (op == "#CG1_OFF")
                scene.remove(-1);
            else if (op == "#JISIN") {
                scene.shakeMs = duration;
                scene.shakeX = 8;
                scene.shakeY = 6;
            } else if (op == "#STM" || op == "#STL" || op == "#STR") {
                slots = 3;
                actor(op == "#STL" ? 0 : op == "#STM" ? 1 : 2, game->resolved.at(at - 1));
            } else if (op == "#STM_OFF" || op == "#STL_OFF" || op == "#STR_OFF")
                scene.remove(op == "#STL_OFF" ? 0 : op == "#STM_OFF" ? 1 : 2);
            else if (op == "#STZ_OFF") {
                for (int i = 0; i < 3; ++i)
                    scene.remove(i);
            } else if (op == "#BGM")
                scene.music = game->resolved.at(at - 1);
            else if (op == "#BGM_OFF")
                scene.music.clear();
            else if (op == "#SE")
                scene.effect = game->resolved.at(at - 1);
            else if (op == "#SE_OFF")
                scene.stopEffect = true;
            else if (op == "#CG0_OFF")
                scene.background.clear();
            else if (op == "#CG_CLR" || op == "#CG_OFF")
                scene.setBackground({});
            else if (op == "#EVENT_FLAG_ON" || op == "#EVENT_FLAG_OFF") {
                if (args.size() != 2 || value.empty())
                    return fail("标志名无效");
                if (op == "#EVENT_FLAG_ON")
                    flags.insert(value);
                else
                    flags.erase(value);
            } else if (op == "#FADE_SET" || op == "#FADESET") {
                unsigned ticks = 18;
                if (args.size() > 2 || (args.size() == 2 && !integer(value, ticks)) || ticks > 3600)
                    return fail("淡入参数无效");
                duration = int((ticks * 1000 + 59) / 60);
            } else if (op == "#FADE_IN" || op == "#FADEIN" || op == "#FADE_OUT" ||
                       op == "#FADE_OUT_BK" || op == "#FADEOUT_BK" || op == "#FADE_OUT_END" ||
                       op == "#FADEOUT_END") {
                if (op != "#FADE_IN" && op != "#FADEIN") {
                    scene.setBackground({});
                    scene.clearColor = 0xff000000u;
                }
                timer = scene.fadeMs = duration;
                if (timer)
                    return snapshot();
            } else if (op == "#WAIT") {
                unsigned ticks = 0;
                if (args.size() != 2 || !integer(value, ticks) || ticks > 36000)
                    return fail("等待参数无效");
                timer = int((1000 * ticks + 59) / 60);
                if (timer)
                    return snapshot();
            } else if (op == "#MES_OFF" || op == "#MES_CLR") {
                window = false;
                text.clear();
            } else if (op == "#MWAIT" || op == "#PAGE" || op == "#KEYWAIT")
                return snapshot();
            else
                return fail("未实现的 MBT0 指令 " + op);
        }
        return fail("MBT0 连续指令过多");
    }

    bool step(int choice = -1) {
        if (selection) {
            if (choice < 0 || size_t(choice) >= choices.size() || mark.count >= mark.answers.size())
                return fail("选择无效");
            auto dst = selection->jump.find(unsigned(choice));
            if (dst == selection->jump.end())
                return fail("缺少选择目标");
            at = dst->second;
            mark.answers[mark.count++] = u8(choice);
            selection = nullptr;
            choices.clear();
        } else if (choice != -1)
            return fail("没有活动选项");
        text.clear();
        speaker.clear();
        scene.voice.clear();
        scene.effect.clear();
        scene.stopEffect = false;
        scene.fadeMs = scene.shakeMs = timer = 0;
        return game->introduction.empty() ? binary() : message();
    }
    bool restore(Program &p, const string &, const Bookmark &saved) {
        if (!saved.page || saved.page > 250000 || saved.count > saved.answers.size())
            return false;
        begin(p);
        while (mark.page < saved.page) {
            int choice = -1;
            if (selection) {
                if (mark.count >= saved.count)
                    return false;
                choice = saved.answers[mark.count];
            }
            if (!step(choice))
                return false;
        }
        return mark.count == saved.count;
    }
    static bool verify(Program &p) {
        vector<pair<Player, int>> work;
        Player start;
        start.begin(p);
        work.emplace_back(std::move(start), -1);
        size_t budget = 1000000;
        while (!work.empty()) {
            auto [vm, choice] = std::move(work.back());
            work.pop_back();
            for (;;) {
                if (!budget--)
                    return p.fail("Lambda 分支验证超过上限");
                if (!vm.step(choice)) {
                    if (!vm.ended)
                        return p.fail(vm.error.empty() ? "Lambda 剧本执行失败" : vm.error);
                    if (!vm.hasText)
                        return p.fail("Lambda 入口没有可见对白");
                    break;
                }
                choice = -1;
                if (vm.selection) {
                    if (work.size() + vm.choices.size() > 2048)
                        return p.fail("Lambda 分支层级过多");
                    for (size_t i = 1; i < vm.choices.size(); ++i)
                        work.emplace_back(vm, int(i));
                    choice = 0;
                }
            }
        }
        return true;
    }
};
} // namespace lambda_cls
