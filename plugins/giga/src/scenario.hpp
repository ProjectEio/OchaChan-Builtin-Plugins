#pragma once
#include "events.hpp"

namespace giga {
struct Player : EventState {
    Bookmark mark{};
    u32 pc = absent, steps = 0;
    vector<u32> stack;
    vector<Choice> choices;
    string text, chapter;
    set<string> replays;
    bool ended = false, hasDialogue = false, dialogueChoice = false, restoreAudio = false;
    u32 voiceLine = 0;
    bool begin(const Script &p, u32 entry) {
        if (entry >= p.code.size())
            return false;
        program = &p;
        pc = entry;
        random = p.fingerprint;
        data["RESULT"] = 0;
        for (auto &name : p.vars)
            data.emplace(name, 0);
        return true;
    }
    bool answer(int choice) {
        if (choices.empty())
            return choice == -1;
        if (choice < 0 || size_t(choice) >= choices.size() || mark.count >= mark.answers.size())
            return false;
        if (dialogueChoice) {
            dialog = choice == 0 ? 1 : 0;
            dialogueChoice = false;
        } else {
            pc = u32(choices[choice].result);
            pick = choice;
        }
        mark.answers[mark.count++] = u8(choice);
        choices.clear();
        return true;
    }
    bool branch(const Line &line, View row) {
        auto op = line.action;
        Int test = 1;
        if (op == Action::If) {
            if (!value(*program, row.subspan(1), test))
                return false;
            if (!test)
                pc = line.target;
            return true;
        }
        if (op == Action::Else) {
            pc = line.target;
            return true;
        }
        if (op == Action::GoIf || op == Action::CallIf || op == Action::ReturnIf) {
            Arguments args;
            if (!callArguments(row, args) || args.empty() || !value(*program, args[0], test))
                return false;
            if (!test)
                return true;
        }
        if (op == Action::Return || op == Action::ReturnIf) {
            if (stack.empty())
                return false;
            pc = stack.back();
            stack.pop_back();
            return true;
        }
        if (op == Action::Call || op == Action::CallIf) {
            if (stack.size() >= 128)
                return false;
            stack.push_back(pc);
        }
        pc = line.target;
        return true;
    }
    bool caption(u32 index, const Arguments &a) {
        if (!stringAt(a, 0, speaker) || !stringAt(a, 1, track) || !stringAt(a, 2, actor))
            return false;
        if (!track.empty() && !program->sound(index, track))
            return false;
        if (actor.empty())
            actor = speaker;
        messageVisible = true;
        voiceLine = 0;
        return true;
    }
    bool body(const string &line) {
        text = speaker.empty() ? line : "【" + speaker + "】\n" + line;
        if (!voiceLine++)
            scene.voice = track;
        hasDialogue = shown = true;
        messageVisible = true;
        return !text.empty() && text.size() <= 16384;
    }
    bool question(const Arguments &a, bool dialogBox) {
        int flags = 1;
        if (a.empty() || a.size() > (dialogBox ? 2u : 1u) || !stringAt(a, 0, text) ||
            text.empty() || !number(a, 1, flags, 1, 3, 1) || flags == 2)
            return false;
        hasDialogue = shown = true;
        messageVisible = true;
        if (dialogBox) {
            if (flags == 3) {
                dialogueChoice = true;
                choices = {{"是", 1}, {"否", 0}};
            } else
                dialog = 1;
        }
        return true;
    }
    bool instruction(u32 index) {
        auto &line = program->code[index];
        auto row = program->tokens(line);
        pc = line.next;
        using enum Action;
        switch (line.action) {
        case Empty:
        case Declare:
        case Label:
        case Block:
        case Close:
        case MenuTargets:
            return true;
        case Go:
        case GoIf:
        case Call:
        case CallIf:
        case Return:
        case ReturnIf:
        case If:
        case Else:
            return branch(line, row);
        case Set:
            return assign(*program, row);
        case End:
            pc = absent;
            stack.clear();
            return true;
        case EndText:
            speaker.clear();
            actor.clear();
            track.clear();
            return true;
        case Body:
            return body(row.front().spelling);
        case Layer:
            return layer(index, row.front().spelling);
        case Menu: {
            auto &m = program->menus.at(index);
            for (size_t i = 0; i < m.destinations.size(); ++i)
                choices.push_back({m.captions[i], int(m.destinations[i])});
            shown = true;
            return true;
        }
        case Extension:
        case Object: {
            auto &v = row[commandIndex(row)];
            string name = v.kind == Symbol::Call ? program->function(v) : v.spelling;
            return program->report(index, "未实现命令 " + name);
        }
        default:
            break;
        }
        Arguments args;
        if (!callArguments(row, args))
            return false;
        switch (line.action) {
        case Party:
            return party(program->function(row[commandIndex(row)]), args);
        case Progress:
            return progress(program->function(row[commandIndex(row)]), args);
        case Notice:
            return question(args, false);
        case Text:
            return caption(index, args);
        case Dialog:
        case Message:
            return question(args, line.action == Dialog);
        case Title:
            return args.size() == 1 && stringAt(args, 0, chapter);
        case Record: {
            string id;
            if (args.size() != 1 || !stringAt(args, 0, id) || id.empty())
                return false;
            replays.insert(std::move(id));
            return true;
        }
        case EndRecord:
            return args.empty();
        case Save:
            return program->report(index, "未实现脚本自动存档");
        default:
            return media(index, line.action, args, row);
        }
    }
    bool step(int choice = -1) {
        if (!program || ended || !answer(choice))
            return false;
        resetPage();
        restoreAudio = false;
        text.clear();
        u32 startStep = steps;
        while (pc != absent) {
            auto index = pc;
            if (pc >= program->code.size() || ++steps > 4000000 || steps - startStep > 100000)
                return program->report(index, "执行步数或目标超限");
            if (!instruction(index))
                return program->report(index, "命令参数或状态不支持");
            if (shown) {
                if (++mark.page > 200000)
                    return program->report(index, "页数超限");
                return true;
            }
        }
        if (!stack.empty())
            return program->report(absent, "子程序没有返回");
        ended = true;
        return false;
    }
    bool restore(const Script &p, const string &, const Bookmark &m) {
        if (!m.valid(200000) || !begin(p, p.start) || !m.replayChoices(*this))
            return false;
        restoreAudio = true;
        return true;
    }
    static bool validate(const Script &p) {
        Player fresh;
        if (!fresh.begin(p, p.start))
            return false;
        struct Branch {
            Player state;
            int choice;
        };
        vector<Branch> todo;
        todo.push_back({std::move(fresh), -1});
        size_t total = 0, branches = 0;
        while (!todo.empty()) {
            auto [vm, answer] = std::move(todo.back());
            todo.pop_back();
            while (true) {
                auto previous = vm.steps;
                bool more = vm.step(answer);
                total += vm.steps - previous;
                if (total > 6000000)
                    return p.report(vm.pc, "路径校验超限");
                if (!more) {
                    if (!vm.ended || !vm.hasDialogue)
                        return p.report(vm.pc, "剧情无法到达正文或结尾");
                    break;
                }
                if (vm.choices.empty()) {
                    answer = -1;
                    continue;
                }
                if (vm.mark.count >= vm.mark.answers.size() ||
                    todo.size() + vm.choices.size() > 128 ||
                    (branches += vm.choices.size()) > 10000)
                    return p.report(vm.pc, "选项校验超限");
                for (size_t i = vm.choices.size(); i > 1; --i)
                    todo.push_back({vm, int(i - 1)});
                answer = 0;
            }
        }
        return true;
    }
};
} // namespace giga
