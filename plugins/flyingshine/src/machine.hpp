#pragma once
#include "presentation.hpp"

namespace flyingshine {
inline constexpr unsigned maxPages = 4194304;
struct Mark {
    unsigned page = 0;
    vector<u8> answers;
    vector<int32_t> initial;
    bool intro = false;
    Mark() = default;
    explicit Mark(unsigned n) : page(n) {}
    bool valid() const {
        return page && page <= maxPages && answers.size() < page && answers.size() <= 16384 &&
               initial.size() <= 1024;
    }
};
struct Player : Presentation {
    static constexpr int64_t maxCycles = 16777216;
    const Program *program = nullptr;
    Mark mark;
    vector<Choice> choices;
    string text, buffer;
    bool ended = false, append = false, shown = false, opening = false, title = false,
         filmActive = false;
    bool clearVoice = false;
    map<string, int> vars;
    set<string> changed;
    size_t pc = 0, at = 0;
    vector<size_t> calls;
    size_t cycles = 0;
    string error;

    bool bad(const string &s) {
        error = s;
        return false;
    }
    void begin(const Program &p, bool intro = false) {
        program = &p;
        opening = mark.intro = intro;
        pc = intro ? 0 : p.story;
        vars = p.variables;
        for (auto &[key, value] : p.profile)
            vars[key] = value;
        for (auto &key : p.globals)
            mark.initial.push_back(vars.at(key));
        scene.clearColor = 0xff000000;
    }
    bool sync(Program &p) {
        bool dirty = false;
        for (auto &key : changed)
            if (p.profile.at(key) != vars.at(key)) {
                p.profile.at(key) = vars.at(key);
                dirty = true;
            }
        changed.clear();
        return dirty;
    }
    bool test(const Instruction &ins) const {
        int v = vars.at(ins.name);
        switch (ins.b) {
        case 0:
            return v == ins.a;
        case 1:
            return v != ins.a;
        case 2:
            return v > ins.a;
        case 3:
            return v < ins.a;
        case 4:
            return v >= ins.a;
        case 5:
            return v <= ins.a;
        default:
            return false;
        }
    }
    bool page() {
        if (mark.page >= maxPages)
            return bad("页数超出限制");
        ++mark.page;
        return true;
    }
    bool finish() {
        if (append || !buffer.empty() || filmActive || !moves.empty())
            return bad("未完成的画面或文本");
        ended = true;
        return false;
    }
    bool step(int answer = -1) {
        if (!program || ended || !error.empty() || title)
            return false;
        if (!choices.empty()) {
            if (size_t(answer) >= choices.size() || mark.answers.size() >= 16384)
                return bad("选择无效");
            mark.answers.push_back(u8(answer));
            vars["$b"] = choices[answer].result;
            choices.clear();
        } else if (answer != -1)
            return bad("没有等待选择");
        resetFrame();
        if (clearVoice) {
            silenceVoice();
            clearVoice = false;
        }
        if (!append)
            text.clear();
        for (int budget = 0; budget < 32768 && ++cycles <= maxCycles; ++budget) {
            if (pc >= program->code.size())
                return bad("指令指针越界");
            at = pc++;
            auto &ins = program->code[at];
            switch (ins.op) {
            case Op::Text:
            case Op::Break: {
                if (ins.op == Op::Break || (!buffer.empty() && buffer.back() != '\n'))
                    buffer += '\n';
                if (buffer.size() + ins.name.size() > 16384)
                    return bad("页面文字过长");
                buffer += ins.name;
                break;
            }
            case Op::Page:
            case Op::Line:
                if (window == Window::Closed || window == Window::Movie ||
                    window == Window::Title || window == Window::Replay)
                    return bad("当前窗口不能显示文本");
                if (!append && buffer.empty() && scene.sprites.empty())
                    return bad("空白页面");
                if (text.size() + buffer.size() + 1 > 32768)
                    return bad("正文超出限制");
                if (append && !buffer.empty())
                    text += '\n';
                text += buffer;
                buffer.clear();
                append = ins.op == Op::Line;
                clearVoice = true;
                shown |= !text.empty();
                return page();
            case Op::Clear:
                text.clear();
                buffer.clear();
                append = false;
                break;
            case Op::Choice:
                if (append || !buffer.empty())
                    return bad("选项前的文本尚未提交");
                if (opening || window == Window::Closed || window == Window::Movie)
                    return bad("当前窗口不接受选择");
                text = ins.name;
                for (auto &label : ins.options)
                    choices.push_back({label, int(choices.size()) + 1});
                clearVoice = true;
                return page();
            case Op::Assign:
            case Op::Add:
            case Op::Subtract: {
                int64_t value = ins.a;
                if (ins.op != Op::Assign)
                    value = vars.at(ins.name) + (ins.op == Op::Add ? value : -value);
                if (value < INT32_MIN || value > INT32_MAX)
                    return bad("变量运算超出范围");
                vars.at(ins.name) = int(value);
                if (program->profile.contains(ins.name))
                    changed.insert(ins.name);
                break;
            }
            case Op::Conditional:
            case Op::Unless:
                if (test(ins) == (ins.op == Op::Conditional))
                    pc = ins.target;
                break;
            case Op::Call:
                if (calls.size() >= 64 || ins.target >= program->code.size())
                    return bad("子脚本无法调用");
                calls.push_back(pc);
                [[fallthrough]];
            case Op::Jump:
            case Op::File:
                if (ins.target >= program->code.size())
                    return bad("目标脚本不存在");
                pc = ins.target;
                break;
            case Op::Return:
                if (calls.empty())
                    return finish();
                pc = calls.back();
                calls.pop_back();
                break;
            case Op::Boundary:
                return bad("执行到子脚本之外");
            case Op::Close:
                if (filmActive || !moves.empty())
                    return bad("窗口仍在播放");
                close();
                break;
            case Op::Window:
                window = Window(ins.a);
                if (window == Window::Title) {
                    if (filmActive || !moves.empty() || !buffer.empty() || append)
                        return bad("尚未完成窗口");
                    title = true;
                    ended = true;
                    return false;
                }
                if (window == Window::Replay)
                    return bad("回看窗口缺少调用上下文");
                break;
            case Op::Graphic:
            case Op::Position:
            case Op::Visible:
            case Op::Show:
            case Op::Hide:
            case Op::Move:
            case Op::Run:
            case Op::Frame:
            case Op::Transition:
                if (window == Window::Closed || !graphic(ins))
                    return bad("图层或动画状态无效");
                if (timer)
                    return page();
                break;
            case Op::Movie:
                if (window != Window::Movie || filmActive)
                    return bad("影片窗口无效");
                movie = ins.name;
                filmActive = true;
                skippable = ins.a != 0;
                return page();
            case Op::EndMovie:
                if (!filmActive)
                    return bad("没有正在播放的影片");
                filmActive = false;
                break;
            case Op::Audio:
            case Op::Stop:
                sound(ins);
                break;
            case Op::Hold:
                timer = unsigned(ins.a);
                skippable = ins.b == 0;
                return page();
            case Op::TextMode:
                mode = ins.a;
                break;
            case Op::Box:
                box = ins.a;
                break;
            case Op::Font:
                fontSize = ins.a;
                break;
            }
        }
        return bad("脚本执行超出限制");
    }
    bool restore(const Program &p, const string &, const Mark &save) {
        if (!save.valid() || (save.intro && !p.title))
            return false;
        begin(p, save.intro);
        if (!save.initial.empty()) {
            if (save.initial.size() != p.globals.size())
                return false;
            mark.initial = save.initial;
            for (size_t i = 0; i < save.initial.size(); ++i)
                vars.at(p.globals[i]) = save.initial[i];
        }
        while (mark.page < save.page) {
            int pick = -1;
            if (!choices.empty()) {
                size_t i = mark.answers.size();
                if (i >= save.answers.size())
                    return false;
                pick = save.answers[i];
            }
            if (!step(pick))
                return false;
        }
        if (mark.answers.size() != save.answers.size())
            return false;
        if (!save.initial.empty())
            changed.clear();
        for (auto &c : tracks) {
            if (!c.loop && !c.dirty)
                c.key.clear();
            c.dirty = true;
        }
        return true;
    }
    bool restore(const Program &p, const string &entry, const Bookmark &save) {
        if (!save.valid(131072))
            return false;
        Mark converted(save.page);
        converted.answers.assign(save.answers.begin(), save.answers.begin() + save.count);
        return restore(p, entry, converted);
    }
    static bool validate(const Program &p);
};
} // namespace flyingshine
#include "routes.hpp"
