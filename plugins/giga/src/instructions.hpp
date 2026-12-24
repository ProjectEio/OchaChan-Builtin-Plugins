#pragma once
#include "program.hpp"
#include <span>

namespace giga {
using View = std::span<const Token>;
using Arguments = vector<View>;
constexpr u32 absent = UINT32_MAX;
enum class Action {
    Empty,
    Declare,
    Label,
    Text,
    EndText,
    Body,
    Layer,
    Set,
    Go,
    GoIf,
    Call,
    CallIf,
    Return,
    ReturnIf,
    End,
    If,
    Else,
    Block,
    Close,
    MenuTargets,
    Menu,
    Title,
    Wait,
    Click,
    Message,
    Dialog,
    Background,
    Event,
    Clear,
    Color,
    Stand,
    EndStand,
    ClearAll,
    Move,
    Face,
    FaceSync,
    Shake,
    StopShake,
    Flash,
    FlashWait,
    Music,
    Effect,
    Voice,
    SoundWait,
    Show,
    Hide,
    ClearText,
    Object,
    Record,
    EndRecord,
    Save,
    Party,
    Notice,
    Progress,
    Extension
};
struct Line {
    u32 file = 0, index = 0, next = absent, target = absent;
    Action action = Action::Empty;
};
struct Menu {
    vector<u32> destinations;
    vector<string> captions;
};
inline bool arguments(View t, Arguments &out) {
    if (!t.empty() && t.back().punct(Semicolon))
        t = t.first(t.size() - 1);
    if (t.empty())
        return true;
    if (t.size() < 2 || !t.front().punct(Left) || !t.back().punct(Right))
        return false;
    t = t.subspan(1, t.size() - 2);
    if (t.empty())
        return true;
    size_t begin = 0;
    int nesting = 0;
    for (size_t i = 0; i < t.size(); ++i) {
        auto &v = t[i];
        if (v.punct(Left)) {
            if (++nesting > 32)
                return false;
        } else if (v.punct(Right)) {
            if (--nesting < 0)
                return false;
        } else if (v.punct(Comma) && !nesting) {
            out.push_back(t.subspan(begin, i - begin));
            if (out.size() > 128)
                return false;
            begin = i + 1;
        }
    }
    out.push_back(t.subspan(begin));
    return !nesting;
}
inline bool stringParam(View tokens, string &v) {
    if (tokens.size() != 1 || !tokens[0].isString())
        return false;
    v = tokens[0].spelling;
    return true;
}
inline size_t commandIndex(View row) {
    return !row.empty() && (row.front().punct(14) || row.front().punct(Comma)) ? 1 : 0;
}
inline bool callArguments(View row, Arguments &out) {
    auto start = commandIndex(row);
    return start < row.size() && arguments(row.subspan(start + 1), out);
}
struct Code : Program {
    vector<Line> code;
    vector<u32> starts;
    map<string, u32> globals;
    map<string, u32> fileIds;
    vector<map<string, u32>> local;
    map<u32, Menu> menus;
    set<string> vars;
    u32 start = absent;
    View tokens(const Line &line) const { return sources[line.file].rows[line.index]; }
    string where(u32 pc) const {
        if (pc >= code.size())
            return "MOA";
        auto &t = code[pc];
        return "MOA " + sources[t.file].file + "+" + to_string(t.index);
    }
    bool error(u32 pc, string reason) { return fail(where(pc) + " " + reason); }
    bool bind(const Declaration &d, u32 file = absent) {
        auto src = fileIds.find(resourceName(d.file));
        if (src == fileIds.end() || (file != absent && file != src->second))
            return false;
        auto i = src->second;
        if (d.slot || d.line >= sources[i].rows.size())
            return false;
        auto pc = starts[i] + d.line;
        auto t = tokens(code[pc]);
        bool global = file == absent;
        if (d.kind != (global ? 5u : 1u) || t.size() != 1 ||
            t[0].kind != (global ? Macro : Label) || t[0].flags != 4 || t[0].spelling != d.name)
            return false;
        return (global ? globals : local[i]).emplace(d.name, pc).second;
    }
    bool resolve(u32 file, View value, u32 &pc) const {
        if (value.size() != 1 || !value[0].isLabel())
            return false;
        auto &key = value[0].spelling;
        auto &table = key.starts_with("@") ? local[file] : globals;
        auto it = table.find(key);
        if (it == table.end())
            return false;
        pc = it->second;
        return true;
    }
    static Action identify(const string &name) {
        using enum Action;
        static const map<string, Action> known{{"text", Text},
                                               {"endtext", EndText},
                                               {"go", Go},
                                               {"goif", GoIf},
                                               {"gosub", Call},
                                               {"gosubif", CallIf},
                                               {"return", Return},
                                               {"returnif", ReturnIf},
                                               {"exit", End},
                                               {"jumptotitle", End},
                                               {"sel.go", MenuTargets},
                                               {"sel", Menu},
                                               {"setgamedatatitle", Title},
                                               {"wa.time", Wait},
                                               {"wa.click", Click},
                                               {"msg", Message},
                                               {"msgn", Message},
                                               {"dlg", Dialog},
                                               {"msg.hide", Hide},
                                               {"msg.show", Show},
                                               {"msg.clear", ClearText},
                                               {"bg", Background},
                                               {"ev", Event},
                                               {"fin", Clear},
                                               {"bg.color", Color},
                                               {"stand", Stand},
                                               {"endstand", EndStand},
                                               {"sp.clearall", ClearAll},
                                               {"sp.act_move", Move},
                                               {"fc", Face},
                                               {"fc.sync", FaceSync},
                                               {"shake", Shake},
                                               {"shake.end", StopShake},
                                               {"flash", Flash},
                                               {"flash.wa", FlashWait},
                                               {"bgm", Music},
                                               {"se", Effect},
                                               {"se_0", Effect},
                                               {"se_1", Effect},
                                               {"se_2", Effect},
                                               {"se_3", Effect},
                                               {"se.wa", SoundWait},
                                               {"vo", Voice},
                                               {"rp.set", Record},
                                               {"rp.end", EndRecord},
                                               {"autosave", Save},
                                               {"egs_addmember", Party},
                                               {"egs_addfixmembers", Party},
                                               {"egs_clearfixmembers", Party},
                                               {"egs_changememberskill", Party},
                                               {"egs_addmoney", Party},
                                               {"egs_setshoplevel", Party},
                                               {"egs_showinstantmessage", Notice},
                                               {"egs_setstageobjectvisible", Progress},
                                               {"egs_setstageobjectstate", Progress},
                                               {"egs_setstageactionenabled", Progress},
                                               {"egs_setstageplayableflag", Progress},
                                               {"egs_setheroinebtnenable", Progress},
                                               {"egs_setheroinebtnvisible", Progress},
                                               {"setextraoption", Progress}};
        auto it = known.find(name);
        return it == known.end() ? Extension : it->second;
    }
    bool classify(u32 pc) {
        auto &cmd = code[pc];
        auto row = tokens(cmd);
        if (row.empty())
            return true;
        auto &a = row.front();
        auto &op = cmd.action;
        switch (a.kind) {
        case Macro:
        case Label: {
            auto &table = a.kind == Macro ? globals : local[cmd.file];
            auto it = table.find(a.spelling);
            op = Action::Label;
            return it != table.end() && it->second == pc;
        }
        case Body:
            op = Action::Body;
            return row.size() == 1 && a.flags == 4 && !a.spelling.empty();
        case Literal:
            op = Action::Layer;
            return row.size() == 1 && a.isString() && !a.spelling.empty();
        case 18:
        case 19:
        case 22:
        case 23:
            op = Action::Declare;
            return true;
        case 27:
        case 28:
            op = a.kind == 27 ? Action::If : Action::Else;
            return true;
        case 36:
        case 37:
            op = a.kind == 36 ? Action::Block : Action::Close;
            return row.size() == 1;
        case Halt:
            op = Action::End;
            return row.size() == 1 && a.flags == 0;
        }
        auto pos = commandIndex(row);
        if (pos >= row.size())
            return false;
        auto &head = row[pos];
        if (head.isName()) {
            if (head.kind == External && !vars.contains(head.spelling))
                return false;
            op = Action::Set;
            return row.size() >= pos + 3;
        }
        if (head.kind == Object) {
            op = Action::Object;
            return head.flags == 4 && !head.spelling.empty();
        }
        if (head.kind != Call)
            return false;
        auto fn = function(head);
        if (fn.empty() || (head.bits == 910 && fn != "text" && fn != "msg.img") ||
            (head.bits == 911 && fn != "endtext") || (fn == "text" && head.bits != 910) ||
            (fn == "endtext" && head.bits != 911))
            return false;
        op = identify(fn);
        Arguments args;
        if (!callArguments(row, args))
            return false;
        switch (op) {
        case Action::Go:
        case Action::Call:
        case Action::GoIf:
        case Action::CallIf:
            return args.size() == (op == Action::Go || op == Action::Call ? 1u : 2u) &&
                   resolve(cmd.file, args.back(), cmd.target);
        case Action::Return:
        case Action::End:
        case Action::EndText:
        case Action::EndStand:
            return args.empty();
        case Action::ReturnIf:
            return args.size() == 1;
        case Action::Text:
            return args.size() <= 3 && all_of(args.begin(), args.end(), [](View v) {
                       return v.empty() || (v.size() == 1 && v.front().isString());
                   });
        default:
            return true;
        }
    }
    bool condition(u32 pc, vector<u32> &ends) {
        auto &line = code[pc];
        auto &v = tokens(line).front();
        bool test = line.action == Action::If;
        if (v.flags != 2 || line.next == absent || v.destination != line.index + 1 ||
            (test ? (v.condition != line.index || v.position != 2)
                  : (v.condition != absent || v.position != absent)))
            return false;
        auto &open = code[line.next];
        if (open.action != Action::Block)
            return false;
        auto &brace = tokens(open).front();
        if (brace.flags != 3 || brace.bits != (test ? 3u : 4u) || brace.condition != 0 ||
            brace.position != absent || brace.destination <= open.index ||
            brace.destination >= sources[line.file].rows.size())
            return false;
        auto last = starts[line.file] + brace.destination;
        auto &close = code[last];
        if (close.action != Action::Close || tokens(close).front().bits != brace.bits ||
            tokens(close).front().flags != 1 || (!ends.empty() && last >= ends.back()))
            return false;
        if (!test && (!line.index || code[pc - 1].action != Action::Close ||
                      tokens(code[pc - 1]).front().bits != 3))
            return false;
        ends.push_back(last);
        line.target = close.next;
        if (test && close.next != absent && code[close.next].action == Action::Else)
            line.target = code[close.next].next;
        return true;
    }
    bool menu(u32 pc) {
        auto &cmd = code[pc];
        if (cmd.next == absent || code[cmd.next].action != Action::Menu)
            return false;
        Arguments left, right;
        if (!callArguments(tokens(cmd), left) || !callArguments(tokens(code[cmd.next]), right) ||
            left.empty() || left.size() > 64 || left.size() != right.size())
            return false;
        auto &m = menus[cmd.next];
        for (size_t j = 0; j < left.size(); ++j) {
            string caption;
            u32 dest;
            if (!resolve(cmd.file, left[j], dest) || !stringParam(right[j], caption) ||
                caption.empty())
                return false;
            m.captions.push_back(std::move(caption));
            m.destinations.push_back(dest);
        }
        return true;
    }
    bool blocks(u32 file) {
        using enum Action;
        Action block = Empty;
        size_t members = 0;
        vector<u32> ends;
        for (u32 pc = starts[file]; pc != absent; pc = code[pc].next) {
            auto &line = code[pc];
            auto op = line.action;
            if (op == Empty)
                continue;
            if (block != Empty) {
                if ((block == Text && op == Body) || (block == Stand && op == Layer)) {
                    ++members;
                    continue;
                }
                if ((block == Text && op != EndText) || (block == Stand && op != EndStand) ||
                    !members)
                    return error(pc, "无效的正文或立绘块");
                block = Empty;
                continue;
            }
            switch (op) {
            case Text:
            case Stand:
                block = op;
                members = 0;
                break;
            case EndText:
            case EndStand:
            case Layer:
                return error(pc, "语句位于块外");
            case MenuTargets:
                if (!menu(pc))
                    return error(pc, "选项和目标不匹配");
                break;
            case Menu:
                if (!menus.contains(pc))
                    return error(pc, "选项缺少目标");
                break;
            case If:
            case Else:
                if (!condition(pc, ends))
                    return error(pc, "条件跳转位置无效");
                break;
            case Block:
                if (!line.index || (code[pc - 1].action != If && code[pc - 1].action != Else))
                    return error(pc, "缺少条件");
                break;
            case Close:
                if (ends.empty() || ends.back() != pc)
                    return error(pc, "条件块未配对");
                ends.pop_back();
                break;
            default:
                break;
            }
        }
        return block == Empty && ends.empty();
    }
    bool link() {
        local.resize(sources.size());
        for (u32 f = 0; f < sources.size(); ++f) {
            auto &src = sources[f];
            if (!fileIds.emplace(resourceName(src.file), f).second)
                return fail("MOA 重复脚本");
            starts.push_back(src.rows.empty() ? absent : u32(code.size()));
            for (u32 i = 0; i < src.rows.size(); ++i)
                code.push_back({f, i, i + 1 < src.rows.size() ? u32(code.size() + 1) : absent});
        }
        for (auto &v : variables)
            if (!vars.insert(v.name).second)
                return fail("MOA 变量重名");
        for (auto &d : labels)
            if (!bind(d))
                return fail("MOA 全局标签无效");
        for (u32 f = 0; f < sources.size(); ++f)
            for (auto &d : sources[f].labels)
                if (!bind(d, f))
                    return fail("MOA 局部标签无效");
        for (u32 pc = 0; pc < code.size(); ++pc)
            if (!classify(pc))
                return error(pc, "命令、参数或跳转无效");
        for (u32 i = 0; i < sources.size(); ++i)
            if (!blocks(i))
                return fail("MOA 块未结束");
        if (globals.contains("MAIN"))
            start = globals.at("MAIN");
        else if (sources.size() == 1)
            start = starts.front();
        if (start == absent)
            return fail("MOA 缺少 MAIN 入口");
        return true;
    }
};
} // namespace giga
