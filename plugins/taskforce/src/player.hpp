#pragma once
#include "presentation.hpp"

namespace taskforce {
struct Globals {
    u32 count = 0;
    struct Variable {
        u32 index;
        int value;
    };
    array<Variable, 512> items{};
    bool collect(const Names &vars) {
        count = 0;
        for (auto &[name, v] : vars) {
            if (!name.starts_with("global(") || !name.ends_with(')'))
                continue;
            int id = 0;
            if (count == items.size() ||
                !number(string_view(name).substr(7, name.size() - 8), id) || id < 0 || id > 65535)
                return false;
            items[count++] = {u32(id), int(v)};
        }
        return true;
    }
    bool apply(Names &vars) const {
        if (count > items.size())
            return false;
        for (u32 i = 0; i < count; ++i) {
            auto &v = items[i];
            if (v.index > 65535)
                return false;
            vars["global(" + to_string(v.index) + ")"] = v.value;
        }
        return true;
    }
};
struct Bookmark {
    u32 page = 0, count = 0, voices = 1;
    array<u32, 2048> answers{};
    Globals origin;
};
struct Player : Presentation {
    struct Return {
        size_t pc, loops;
        bool macro;
    };
    struct Loop {
        string key;
        int end;
        size_t pc;
    };
    vector<Return> calls;
    vector<Loop> loops;
    Bookmark mark;
    size_t pc = 0;
    u32 cycles = 0, random = 0, resets = 0;
    string error;
    string link;
    bool ended = false;
    void begin(const Assets &arc, bool enableVoices = true) {
        setup(arc);
        voices = enableVoices;
        mark.voices = voices;
        random = arc.scriptSeed;
    }
    bool reset() {
        Player fresh;
        fresh.begin(*game, voices);
        fresh.cycles = cycles;
        fresh.resets = resets + 1;
        fresh.generation = generation;
        fresh.audioCount = audioCount;
        if (!fresh.mark.origin.collect(values) || !fresh.mark.origin.apply(fresh.values))
            return false;
        *this = std::move(fresh);
        return true;
    }
    bool dialogue(const Instruction &ins) {
        string line = ins.arg, name, clip;
        if (pc < game->code.size()) {
            auto &following = game->code[pc];
            if (following.kind == Instruction::Page && following.source == ins.source &&
                following.line == ins.line + 1 &&
                (following.arg.starts_with("「") || following.arg.starts_with("『"))) {
                size_t comma = line.rfind(',');
                if (comma != string::npos)
                    clip = trim(string_view(line).substr(comma + 1));
                name = trim(string_view(line).substr(0, comma));
                line = following.arg;
                ++pc;
            }
        }
        return showLine(std::move(line), std::move(name), std::move(clip));
    }
    bool jump(const map<string, size_t> &table, const string &key, bool call, bool macro) {
        auto it = table.find(lower(key));
        if (it == table.end() || it->second >= game->code.size())
            return false;
        if (call) {
            if (calls.size() >= 128)
                return false;
            calls.push_back({pc, loops.size(), macro});
        } else {
            while (
                !loops.empty() && loops.size() > (calls.empty() ? 0 : calls.back().loops) &&
                (it->second <= loops.back().pc || it->second >= game->code[loops.back().pc].match))
                loops.pop_back();
        }
        pc = it->second;
        return true;
    }
    bool control(const Instruction &ins) {
        auto &op = ins.op;
        auto &arg = ins.arg;
        if (op == "label")
            return true;
        if (op == "macro") {
            if (!ins.match || ins.match <= pc)
                return false;
            pc = ins.match;
            return true;
        }
        if (op == "goto" || op == "gosub")
            return jump(game->labels, arg, op == "gosub", false);
        if (op == "return" || op == "endm" || op == "endmacro") {
            if (!arg.empty() || calls.empty() || calls.back().macro != (op != "return"))
                return false;
            if (loops.size() < calls.back().loops)
                return false;
            loops.resize(calls.back().loops);
            pc = calls.back().pc;
            calls.pop_back();
            return true;
        }
        if (op == "for") {
            size_t eq = arg.find('='), to = lower(arg).find(" to ");
            string key;
            int first = 0, last = 0;
            if (eq >= to || to == string::npos || loops.size() >= 32 || !ins.match ||
                !address(arg.substr(0, eq), key) ||
                !integer(arg.substr(eq + 1, to - eq - 1), first) ||
                !integer(arg.substr(to + 4), last) || !assign(key, first))
                return false;
            if (first > last)
                pc = ins.match;
            else
                loops.push_back({key, last, pc - 1});
            return true;
        }
        if (op == "next") {
            if (loops.empty() || loops.back().pc != ins.match)
                return false;
            auto &loop = loops.back();
            if (!assign(loop.key, values[loop.key] + 1))
                return false;
            if (values[loop.key] <= loop.end)
                pc = loop.pc + 1;
            else
                loops.pop_back();
            return true;
        }
        if (op == "quit") {
            if (!arg.empty())
                return false;
            stop = Stop::Quit;
            ended = true;
            return true;
        }
        return false;
    }
    bool command(const Instruction &ins, int depth = 0) {
        const auto &op = ins.op;
        const auto &arg = ins.arg;
        if (ins.kind == Instruction::Page)
            return dialogue(ins);
        if (ins.kind == Instruction::Call)
            return jump(game->macros, arg, true, true);
        if (ins.kind == Instruction::Assignment)
            return assignment(arg);
        if (ins.kind == Instruction::Conditional) {
            if (depth >= 8)
                return false;
            string condition = lower(arg);
            for (char &ch : condition)
                if (ch == '\t')
                    ch = ' ';
            size_t then = condition.find(" then ");
            double result;
            if (then == condition.npos || !compute(condition.substr(0, then), result))
                return false;
            Instruction action;
            action.source = ins.source;
            action.line = ins.line;
            if (!action.parse(trim(string_view(arg).substr(then + 6))))
                return false;
            return !result || command(action, depth + 1);
        }
        if (op == "label" || op == "goto" || op == "gosub" || op == "return" || op == "macro" ||
            op == "endm" || op == "endmacro" || op == "for" || op == "next" || op == "quit")
            return control(ins);
        auto args = arguments(arg);
        if (!arg.empty() && args.empty())
            return false;
        size_t n = args.size();
        int a = 0, b = 0;
        string x, y;
        if (op == "wait" || op == "kwait" || op == "event_wait_set") {
            if (n != 1 || !integer(arg, a, 0, 600000))
                return false;
            if (op == "event_wait_set") {
                eventWait = a;
                return true;
            }
            return pause(a, op == "kwait");
        }
        if (op == "keywait") {
            stop = Stop::Key;
            return !n;
        }
        if (op == "reset")
            return !n && reset();
        if (op == "schedule")
            return schedule(args);
        if (op == "itemmode" || op == "shopmode_buy" || op == "shopmode_sell")
            return n == 0 && inventoryDialog(op);
        if (op.starts_with("select_") || op.starts_with("mousecursor_"))
            return mapInput(op, args);
        if (op == "layer_fadeout") {
            if (n != 1 || !integer(arg, a, 0, 255) || !layers.contains(a))
                return false;
            auto &v = layers.at(a);
            v.alpha.tween(v.clock(time), eventWait, 0, 0, -255, 0, 1);
            return true;
        }
        if (op == "savewindow" || op == "loadwindow") {
            stop = op == "savewindow" ? Stop::Save : Stop::Load;
            return !n;
        }
        if (op == "select" || op == "setbutton" || op == "getbutton" || op == "clearbutton")
            return input(op, args);
        if (op == "setmessagewindowpos") {
            if (n != 2 || !numbers(args, 0, boxX, boxY) || abs(boxX) > 8192 || abs(boxY) > 8192)
                return false;
            // This instruction addresses the separate MessageWindow component.
            window = "system/messagewindow/base.png";
            return image(window);
        }
        if (op == "window_close") {
            text.clear();
            speaker.clear();
            return !n;
        }
        if (op == "replace_clear") {
            replacements.clear();
            return !n;
        }
        if (op == "replace_set") {
            if (n != 2 || !quoted(args[0], x) || x.empty() || !quoted(args[1], y) ||
                replacements.size() >= 128)
                return false;
            replacements[x] = y;
            return true;
        }
        if (op == "rand") {
            if (n != 3 || !address(args[0], x) || !numbers(args, 1, a, b) || a > b)
                return false;
            random = random * 1664525u + 1013904223u;
            return assign(x, a + int(random % u32(b - a + 1)));
        }
        if (op == "event" || op == "event_fast" || op == "bg") {
            if (n != 1 || !path(arg, x) || !image(x))
                return false;
            prior = background;
            background = std::move(x);
            transitionTime = op == "event" ? eventWait : 0;
            transitionStart = time;
            return true;
        }
        if (op == "scene_start") {
            if (n != 1 || !quoted(arg, sceneId) || sceneId.empty())
                return false;
            scenes.insert(sceneId);
            return true;
        }
        if (op == "scene_end") {
            sceneId.clear();
            return !n;
        }
        if (op == "website") {
            if (n != 1 || !quoted(arg, link) || link.size() > 2048 ||
                !(link.starts_with("http://") || link.starts_with("https://")))
                return false;
            // An external link is informational, never a game entry.
            stop = Stop::Key;
            return true;
        }
        if (op.starts_with("layer_") || op == "chara" || op.starts_with("chara_"))
            return layer(op, args);
        if (op.starts_with("screen_"))
            return screen(op, args);
        if (op.starts_with("bgm") || op == "se" || op.starts_with("se_") || op.starts_with("voice"))
            return audioCommand(op, args);
        return status(op, args);
    }
    int choiceCount() const {
        if (stop == Stop::Inventory)
            return int(displayItems.size());
        if (stop == Stop::Map)
            return int(icons.size());
        if (stop == Stop::Schedule)
            return week.size() < workDays ? int(activities.size()) : 2;
        return stop == Stop::Options   ? int(options.size())
               : stop == Stop::Buttons ? int(buttons.size())
                                       : 0;
    }
    bool advance(int pick = -1) {
        int count = choiceCount();
        bool input = count || stop == Stop::Map;
        if (!game || ended || !error.empty() || mark.page >= 262144 ||
            (input ? pick < 0 || (pick >= count && stop != Stop::Map) ||
                         mark.count >= mark.answers.size()
                   : pick != -1))
            return false;
        if (input) {
            if (stop == Stop::Map && !hitMap(pick))
                return false;
            mark.answers[mark.count++] = u32(pick);
            if (stop == Stop::Inventory) {
                if (!selectItem(pick))
                    return false;
            } else if (stop == Stop::Schedule) {
                if (!plan(pick))
                    return false;
                if (stop == Stop::Schedule) {
                    ++mark.page;
                    return true;
                }
            } else if (stop != Stop::Map) {
                int result = stop == Stop::Buttons ? buttons[pick].code : pick;
                if (!assign(selectTarget, result))
                    return false;
            }
        }
        if (stop == Stop::Delay || stop == Stop::Interruptible)
            time = max(until, time);
        if (stop == Stop::Text)
            silence(1);
        stop = Stop::Running;
        text.clear();
        speaker.clear();
        options.clear();
        link.clear();
        missing.clear();
        for (unsigned steps = 0; steps < 32768 && ++cycles <= 4194304; ++steps) {
            if (pc >= game->code.size()) {
                if (!calls.empty() || !loops.empty())
                    error = "Taskforce 子程序未返回";
                else {
                    ended = true;
                    stop = Stop::Quit;
                }
                return false;
            }
            const auto &ins = game->code[pc++];
            if (!command(ins)) {
                error = game->position(ins) + " 无法执行 " +
                        (ins.kind == Instruction::Page ? "对话" : ins.op);
                if (!missing.empty())
                    error += "，资源缺失或格式无效 " + missing;
                return false;
            }
            if (ended)
                return false;
            if (stop != Stop::Running) {
                ++mark.page;
                return true;
            }
        }
        error = "Taskforce 指令或循环超过限制";
        return false;
    }
    bool restore(const Assets &arc, const Bookmark &save) {
        if (!save.page || save.page > 262144 || save.count > save.answers.size())
            return false;
        if (save.voices > 1)
            return false;
        begin(arc, save.voices != 0);
        mark.origin = save.origin;
        if (!mark.origin.apply(values))
            return false;
        while (mark.page < save.page) {
            bool input = choiceCount() || stop == Stop::Map;
            if (input && mark.count >= save.count)
                return false;
            if (!advance(input ? int(save.answers[mark.count]) : -1))
                return false;
        }
        return mark.count == save.count;
    }
};
} // namespace taskforce
