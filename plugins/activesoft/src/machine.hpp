#pragma once
#include "presentation.hpp"

namespace activesoft {
struct Record : Bookmark {
    struct Click {
        u32 page;
        u32 button;
    };
    array<Click, 512> clicks{};
    u32 clickCount = 0;
    Record() = default;
    Record(u32 page) : Bookmark{page} {}
    Record(const Bookmark &source) : Bookmark(source) {}
    bool consistent() const {
        if (!valid(65536) || clickCount > clicks.size() || count > page)
            return false;
        u32 last = 0;
        for (u32 i = 0; i < clickCount; ++i) {
            auto event = clicks[i];
            if (event.button > 1 || event.page <= last || event.page >= page)
                return false;
            last = event.page;
        }
        return true;
    }
};
struct Player : Presentation {
    static constexpr int width = 640, height = 480;
    Record mark;
    vector<Choice> choices;
    vector<u32> exits;
    int32_t value = 0;
    bool ended = false, hasContent = false;
    std::set<const Unit *> resident;
    bool begin(const Program &p) {
        program = &p;
        randomState = p.fingerprint;
        auto start = p.routine("start", p.entry);
        if (!push(start))
            return false;
        if (p.entry == "$main" && p.modules.contains("init.hgo")) {
            auto init = p.routine("init");
            if (!init)
                return reject("INIT.HGO 缺少入口");
            imports.push_back(init.unit);
            if (init.unit->functions.contains("$cb_init") &&
                !push(Program::local(*init.unit, "$cb_init")))
                return false;
            if (!push(init))
                return false;
        }
        return true;
    }
    bool invoke(const Token &t) {
        string name;
        if (!operand(t, name))
            return false;
        vector<Value> args;
        if (!values(t.args, args))
            return false;
        Routine dest;
        if (t.op == 0x410)
            dest = program->function(*calls.back().module, imports, name);
        else
            dest = program->routine(name);
        if (!dest)
            return reject("函数或模块缺失或重名 " + name);
        if (t.op == 0x1105) {
            if (find(imports.begin(), imports.end(), dest.unit) == imports.end())
                imports.push_back(dest.unit);
        }
        if (t.op == 0x1101) {
            while (!calls.empty())
                pop();
        }
        return push(dest, std::move(args));
    }
    bool finish() {
        auto &current = calls.back();
        auto ret = std::move(current.result);
        value = ret.number;
        bool resume = current.resumeExpression, assigned = current.assigned;
        pop();
        if (calls.empty()) {
            ended = text.empty() && scene.voice.empty();
            return false;
        }
        auto &caller = calls.back();
        if (resume) {
            if (!assigned)
                return reject("作为表达式的调用没有返回值");
            caller.stack.push_back(std::move(ret));
        } else {
            caller.assigned = assigned;
            caller.result = std::move(ret);
        }
        return true;
    }
    bool menu() {
        auto &f = calls.back();
        auto &code = f.module->code;
        auto index = f.menu;
        f.menu = absent;
        choices.clear();
        exits.clear();
        if (mark.count >= mark.answers.size())
            return false;
        while (index < f.end) {
            auto &item = code[index];
            if (item.op == 0x482 || item.op == 0x492)
                break;
            if (item.op != 0x481 && item.op != 0x491)
                return false;
            Value enabled;
            if (!eval(item.args.back(), enabled))
                return false;
            if (enabled.test()) {
                Choice c{item.text, int(index + 1)};
                if (item.op == 0x491) {
                    int field[4];
                    for (int i = 0; i < 4; ++i) {
                        Value e;
                        if (!eval(item.args[i], e) || e.isString)
                            return false;
                        field[i] = e.number;
                    }
                    if (field[2] <= 0 || field[3] <= 0)
                        return false;
                    c.x = 160 + field[0] * 1.5f;
                    c.y = field[1] * 1.5f;
                    c.w = field[2] * 1.5f;
                    c.h = field[3] * 1.5f;
                }
                choices.push_back(std::move(c));
                exits.push_back(item.target);
            }
            index = item.target;
        }
        if (choices.empty())
            return reject("没有可用的选项");
        shown = true;
        return true;
    }
    bool picture(const Token &t) {
        const char *name = t.op == 0x201d   ? "$cb_pic_back"
                           : t.op == 0x201c ? "$cb_pic_top"
                           : t.op == 0x201f ? "$cb_face_disp"
                           : t.op == 0x2016 ? "$cb_black_out"
                           : t.op == 0x2018 ? "$cb_white_out"
                                            : "$cb_trans";
        Routine callback;
        for (auto module : resident) {
            if (!module->functions.contains(name))
                continue;
            if (callback || !(callback = Program::local(*module, name)))
                return reject(string("绘图回调重名 ") + name);
        }
        if (!callback)
            return media(t);
        screen.nativePages = true;
        vector<int> coords;
        vector<Value> args;
        if (t.op == 0x201d || t.op == 0x201c || t.op == 0x201f) {
            string key;
            if (!operand(t, key))
                return false;
            args.emplace_back(key);
            if ((t.op != 0x201c || !key.empty()) && !program->graphic(key))
                return false;
            if (t.op == 0x201d)
                scene.setBackground(key);
            else if (t.op == 0x201f)
                scene.face = key;
            else
                scene.actor = key;
            if (t.op != 0x201f && !arguments(2, coords))
                return false;
        } else if (!arguments(1, coords))
            return false;
        for (auto coord : coords)
            args.emplace_back(coord);
        return push(callback, std::move(args));
    }
    bool execute() {
        if (calls.empty() || ++cycles > maxCycles)
            return reject("执行次数超限");
        auto &f = calls.back();
        if (f.pc >= f.end)
            return reject("指令越过函数末尾");
        if (f.pc == f.menu)
            return menu();
        if (f.pc == f.stop)
            return finish();
        auto current = f.pc;
        auto &t = f.module->code[current];
        if (t.op == 0x101) {
            auto before = calls.size();
            Value v;
            if (!eval(t, v, true))
                return false;
            if (before == calls.size()) {
                f.result = std::move(v);
                value = f.result.number;
                f.assigned = true;
                ++f.pc;
            }
            return true;
        }
        ++f.pc;
        switch (t.op) {
        case 0x301:
            return line(t.text);
        case 0x302:
            lineBreak = true;
            return true;
        case 0x303:
            return control(t.number);
        case 0x410:
        case 0x1101:
        case 0x1103:
        case 0x1105:
            return invoke(t);
        case 0x420:
        case 0x482:
        case 0x492:
            return finish();
        case 0x480:
        case 0x490:
            if (f.menu != absent)
                return false;
            f.menu = t.target;
            return true;
        case 0x4e0: {
            if (!f.assigned || f.result.isString)
                return false;
            auto &cases = f.module->switches.at(current);
            if (auto pick = cases.find(f.result.number); pick != cases.end())
                f.pc = pick->second;
            else if (auto alt = f.module->otherwise.find(current); alt != f.module->otherwise.end())
                f.pc = alt->second;
            return true;
        }
        case 0x4e1:
        case 0x4e2:
        case 0x4e3:
            return true;
        case 0x4fd:
        case 0x4fe:
            if (!f.assigned)
                return false;
            if (f.result.test() == (t.op == 0x4fe))
                f.pc = t.target;
            return true;
        case 0x4ff:
            f.pc = t.target;
            return true;
        case 0x1106:
            ended = true;
            return false;
        case 0x111e:
        case 0x111f:
            (t.op == 0x111e ? f.leftClick : f.rightClick) = t.target;
            return true;
        case 0x1129: {
            string name;
            if (!operand(t, name))
                return false;
            auto module = program->modules.find(Program::script(name));
            if (module == program->modules.end())
                return reject("未找到常驻模块 " + name);
            resident.insert(&module->second);
            return true;
        }
        case 0x2016:
        case 0x2018:
        case 0x2019:
        case 0x201c:
        case 0x201d:
        case 0x201f:
            return picture(t);
        default:
            return settings(t);
        }
    }
    bool step(int select = -1) {
        if (!program || ended || !reason.empty() || mark.page >= 65536 || calls.empty())
            return false;
        if (!choices.empty()) {
            if (size_t(select) >= choices.size() || mark.count >= mark.answers.size())
                return false;
            auto &f = calls.back();
            mark.answers[mark.count++] = u8(select);
            f.pc = u32(choices[select].result);
            f.stop = exits[select];
            f.result = select + 1;
            f.assigned = true;
            choices.clear();
            exits.clear();
            text.clear();
            lineBreak = false;
        } else if (select != -1)
            return false;
        bool wasWait = waitMs > 0;
        waitMs = 0;
        shown = false;
        request = Modal::None;
        if (!wasWait) {
            scene.voice.clear();
            scene.face.clear();
            text.clear();
            lineBreak = false;
        }
        scene.effect.clear();
        scene.stopEffect = false;
        scene.fadeMs = scene.motionMs = 0;
        for (auto &[id, obj] : screen.objects)
            obj.moveMs = obj.fadeMs = 0;
        u32 before = cycles;
        while (cycles - before < 262144) {
            if (calls.empty())
                return false;
            auto &f = calls.back();
            u32 pc = f.pc;
            const Unit *module = f.module;
            if (!execute()) {
                if (!ended && reason.empty()) {
                    if (!program->failure.empty())
                        reject(program->failure);
                    else if (pc < module->code.size()) {
                        char message[100];
                        snprintf(message, sizeof message, "无法执行 HGO 指令 %04X，偏移 %u",
                                 module->code[pc].op, module->code[pc].at);
                        reject(message);
                    }
                }
                return false;
            }
            if (shown) {
                hasContent |= !choices.empty() || !text.empty() || !scene.background.empty() ||
                              !scene.actor.empty() || !scene.face.empty() || bool(screen.visible);
                ++mark.page;
                return true;
            }
        }
        return reject("页面执行次数超限");
    }
    bool interrupt(bool right) {
        if (waitMs <= 0 || !choices.empty() || mark.clickCount >= mark.clicks.size())
            return false;
        for (size_t i = calls.size(); i > 0; --i) {
            auto &f = calls[i - 1];
            auto target = right ? f.rightClick : f.leftClick;
            if (target == absent)
                continue;
            while (calls.size() > i)
                pop();
            f.pc = target;
            f.stack.clear();
            f.cursor = 0;
            f.leftClick = f.rightClick = absent;
            mark.clicks[mark.clickCount++] = {mark.page, u32(right)};
            return true;
        }
        return false;
    }
    bool restore(const Program &p, const string &, const Record &saved) {
        if (!saved.consistent())
            return false;
        *this = Player{};
        if (!begin(p))
            return false;
        while (mark.page < saved.page) {
            int answer = -1;
            if (!choices.empty()) {
                if (mark.count >= saved.count)
                    return false;
                answer = saved.answers[mark.count];
            }
            if (mark.clickCount < saved.clickCount &&
                saved.clicks[mark.clickCount].page == mark.page &&
                !interrupt(saved.clicks[mark.clickCount].button != 0))
                return false;
            if (!step(answer))
                return false;
        }
        return mark.count == saved.count && mark.clickCount == saved.clickCount;
    }
    static bool validate(const Program &p) {
        Player initial;
        if (!initial.begin(p))
            return p.error(initial.reason);
        vector<pair<Player, int>> pending;
        pending.emplace_back(std::move(initial), -1);
        u64 work = 0;
        u32 branches = 0;
        while (!pending.empty()) {
            auto [state, choice] = std::move(pending.back());
            pending.pop_back();
            for (;;) {
                auto before = state.cycles;
                bool output = state.step(choice);
                choice = -1;
                work += state.cycles - before;
                if (work > 16000000)
                    return p.error("分支执行次数超限");
                if (!output) {
                    if (!state.ended || !state.mark.page || !state.hasContent)
                        return p.error(state.reason.empty() ? "运行没有到达可显示页面"
                                                            : state.reason);
                    break;
                }
                if (!state.choices.empty()) {
                    if (++branches > 2048 || pending.size() + state.choices.size() > 512)
                        return p.error("选择分支数量超限");
                    for (int n = int(state.choices.size()) - 1; n >= 0; --n)
                        pending.emplace_back(state, n);
                    break;
                }
            }
        }
        return true;
    }
};
} // namespace activesoft
