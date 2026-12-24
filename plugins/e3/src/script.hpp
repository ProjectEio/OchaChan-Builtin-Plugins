#pragma once
#include "motion.hpp"

namespace e3 {
enum class Op {
    Layer,
    SelectLayer,
    TextLayer,
    BgmLayer,
    SeLayer,
    Motion,
    MsgMotion,
    LayerLoad,
    TextLayerLoad,
    BgmLoad,
    SeLoad,
    Draw,
    TextDraw,
    BgmDraw,
    SeDraw,
    Message,
    Alert,
    Input,
    Input2,
    Wait,
    Moves,
    IfMode,
    CGFlag,
    SceneFlag,
    Reset,
    Select,
    Jump,
    Call,
    Title,
    Exit
};
struct Pick {
    string layer, label, caption;
    size_t target = 0;
};
struct Command {
    Op op{};
    string a, b, c, d, text;
    int n = 0, m = 0;
    size_t line = 0, target = 0;
    vector<Pick> items;
};
using Args = vector<string>;
inline bool token(string_view s) {
    return !s.empty() && s.size() <= 128 && s.find_first_of(" \t\r\n\";,{}:/\\") == s.npos;
}
inline bool parameters(string_view input, Args &out) {
    for (;;) {
        input = trim(input);
        if (input.empty() || out.size() >= 10)
            return false;
        if (input.front() == '"') {
            input.remove_prefix(1);
            auto q = input.find('"');
            // In an unblocked LayerDraw the action identifier can end at
            // the command terminator. This does not apply to quoted paths,
            // dialogue, transition arguments or other commands.
            if (q==input.npos && out.size()==2 && out[0]=="#LayerDraw" && token(input)) {
                out.emplace_back(input);
                return true;
            }
            if (q == input.npos || q > 1024)
                return false;
            out.emplace_back(input.substr(0, q));
            input = trim(input.substr(q + 1));
        } else {
            auto q = input.find(',');
            auto value = trim(input.substr(0, q));
            if (!token(value))
                return false;
            out.emplace_back(value);
            if (q == input.npos)
                return true;
            input = input.substr(q);
        }
        if (input.empty())
            return true;
        if (input.front() != ',')
            return false;
        input.remove_prefix(1);
    }
}
struct Script {
    string path, error;
    map<string, size_t> labels;
    map<string, Action> actions;
    vector<Command> code;
    size_t number = 0;
    bool fail(const string &reason) {
        error = path + " 第 " + to_string(number) + " 行，" + reason;
        return false;
    }
    static bool match(Command &c, const Args &v, bool block) {
        const auto &tag = v[0];
        auto cmd = [&](Op op) {
            c.op = op;
            return true;
        };
        auto setLayer = [&](Op op) {
            return v.size() >= 2 && token(v[1]) && cmd(op) && (c.a = v[1], true);
        };
        auto named = [&](Op op) {
            return v.size() >= 3 && setLayer(op) && token(v[2]) && (c.b = v[2], true);
        };
        auto load = [&](Op op) {
            return v.size() == 3 && setLayer(op) && !(c.b = asset(v[2])).empty();
        };
        auto two = [&]() { return v.size() == 3 && whole(v[1], c.n) && whole(v[2], c.m); };
        if (tag == "#MsgDraw") {
            if ((v.size() != 4 && v.size() != 5) || !whole(v[1], c.n) || !token(v[2]) ||
                !token(v[3]))
                return false;
            c.a = v[2];
            c.b = v[3];
            if (v.size() == 5 && (!block || (c.c = asset(v[4])).empty()))
                return false;
            return cmd(Op::Message);
        }
        if (block) {
            if (tag == "#SelectWait")
                return v.size() == 1 && cmd(Op::Select);
            if (tag == "#Move")
                return v.size() == 2 && setLayer(Op::Motion);
            if (tag == "#MsgMove")
                return v.size() == 4 && setLayer(Op::MsgMotion) && whole(v[2], c.n, 1000) &&
                       whole(v[3], c.m, 128) && c.m;
            return false;
        }
        if (tag == "#ScpCall")
            return v.size() == 2 && !(c.a = asset(v[1])).empty() && c.a.ends_with(".txt") &&
                   cmd(Op::Call);
        if (tag == "#LabelJump")
            return v.size() == 2 && setLayer(Op::Jump);
        if (tag == "#Layer" || tag == "#SelLayer" || tag == "#TextLayer") {
            return v.size() == 4 &&
                   setLayer(tag == "#Layer"      ? Op::Layer
                            : tag == "#SelLayer" ? Op::SelectLayer
                                                 : Op::TextLayer) &&
                   whole(v[2], c.n, 8192) && whole(v[3], c.m, 8192) &&
                   (tag == "#TextLayer" || (c.n && c.m));
        }
        if (tag == "#BGMLayer")
            return v.size() == 2 && setLayer(Op::BgmLayer);
        if (tag == "#SELayer")
            return v.size() == 2 && setLayer(Op::SeLayer);
        if (tag == "#LayerLoad")
            return load(Op::LayerLoad);
        if (tag == "#TextLayerLoad")
            return load(Op::TextLayerLoad);
        if (tag == "#BGMLoad")
            return load(Op::BgmLoad);
        if (tag == "#SELoad")
            return load(Op::SeLoad);
        if (tag == "#LayerDraw") {
            if (!named(Op::Draw))
                return false;
            if (v.size() == 3)
                return true;
            if ((v.size() != 5 && v.size() != 7) || !token(v[4]) || v[4] == c.a)
                return false;
            c.c = v[3];
            c.d = v[4];
            if (c.c == "Cross")
                return v.size() == 5;
            return c.c == "Blind" && v.size() == 7 && whole(v[5], c.n, 256) &&
                   whole(v[6], c.m, 3) && c.n;
        }
        if (tag == "#TextLayerDraw")
            return v.size() == 3 && named(Op::TextDraw);
        if (tag == "#BGMDraw")
            return v.size() == 3 && named(Op::BgmDraw);
        if (tag == "#SEDraw")
            return v.size() == 3 && named(Op::SeDraw);
        if (tag == "#MsgBox")
            return v.size() == 2 && !(c.text = v[1]).empty() && cmd(Op::Alert);
        if (tag == "#IFMode")
            return v.size() == 2 && whole(v[1], c.n, 1) && cmd(Op::IfMode);
        if (tag == "#CGFlag" || tag == "#SCEFlag")
            return two() && c.n < 4096 && c.m < 4096 &&
                   cmd(tag == "#CGFlag" ? Op::CGFlag : Op::SceneFlag);
        if (tag == "#InputWait2" || (tag == "#InputWait" && v.size() == 3))
            return two() && c.n == 1 && c.m > 0 && c.m <= 600 &&
                   cmd(tag == "#InputWait2" ? Op::Input2 : Op::Input);
        if (tag == "#WaitTime")
            return v.size() == 2 && whole(v[1], c.n, 600) && cmd(Op::Wait);
        if (v.size() != 1)
            return false;
        if (tag == "#Reset")
            return cmd(Op::Reset);
        if (tag == "#InputWait")
            return cmd(Op::Input);
        if (tag == "#MoveWait")
            return cmd(Op::Moves);
        if (tag == "#TitleBack")
            return cmd(Op::Title);
        if (tag == "#ExitScp")
            return cmd(Op::Exit);
        return false;
    }
    bool link() {
        for (auto &c : code) {
            number = c.line;
            if (c.op == Op::Jump) {
                auto it = labels.find(c.a);
                if (it == labels.end())
                    return fail("找不到跳转标签 " + c.a);
                c.target = it->second;
            }
            for (auto &pick : c.items) {
                auto it = labels.find(pick.label);
                if (it == labels.end())
                    return fail("找不到选择标签 " + pick.label);
                pick.target = it->second;
            }
        }
        return true;
    }

    bool parse(const string &key, const Bytes &b) {
        path = key;
        if (b.empty() || b.size() > 8u << 20 || find(b.begin(), b.end(), u8(0)) != b.end())
            return fail("剧本编码或长度无效");
        auto source = utf8(string_view(reinterpret_cast<const char *>(b.data()), b.size()));
        if (source.find("\xef\xbf\xbd") != source.npos)
            return fail("CP932 字符无效");
        string_view rest = source;
        auto line = [&]() {
            ++number;
            auto n = rest.find('\n');
            auto part = trim(rest.substr(0, n));
            rest.remove_prefix(n == rest.npos ? rest.size() : n + 1);
            return part;
        };
        while (!rest.empty()) {
            auto row = line();
            if (row.empty() || row.starts_with("//"))
                continue;
            if (!code.empty() && code.back().op == Op::Exit) {
                // AppAccess may append author notes after the final exit instruction.
                if (row.starts_with("/*"))
                    break;
                return fail("脚本结束后仍有指令");
            }
            if (row.size() > 4096 || code.size() >= 100000)
                return fail("指令数或行长度超过上限");
            if (row.front() == '@') {
                if (!row.ends_with(';'))
                    return fail("标签未结束");
                auto label = trim(row.substr(1, row.size() - 2));
                if (!token(label) || !labels.emplace(label, code.size()).second)
                    return fail("标签重复或无效");
                continue;
            }
            bool block = row.ends_with('{');
            if (row.front() != '#' || (!block && !row.ends_with(';')))
                return fail("需要指令或标签");
            row = trim(row.substr(0, row.size() - 1));
            if (block && row.ends_with(','))
                row.remove_suffix(1);
            Command c;
            c.line = number;
            Args fields;
            if (!parameters(row, fields) || !match(c, fields, block))
                return fail("不支持的指令或参数");
            if (block) {
                Action action;
                bool closed = false;
                set<string> slots;
                while (!rest.empty()) {
                    auto s = line();
                    if (s.empty() || s.starts_with("//"))
                        continue;
                    if (s == "};") {
                        closed = true;
                        break;
                    }
                    if (c.op == Op::Message) {
                        if (!c.text.empty())
                            c.text += '\n';
                        if (c.text.size() + s.size() > 8192)
                            return fail("文本框内容过长");
                        c.text += s;
                        continue;
                    }
                    if (s.size() < 3 || s.front() != ',' || s.back() != ',')
                        return fail("记录分隔符无效");
                    Args args;
                    if (!parameters(s.substr(1, s.size() - 2), args))
                        return fail("参数记录无效");
                    if (c.op == Op::Select) {
                        if (args.size() != 5 || !token(args[0]) || !token(args[1]) ||
                            args[2] != "1" || args[3] != "0" || c.items.size() >= 16 ||
                            !slots.insert(args[0]).second)
                            return fail("选项图层或使能条件无效");
                        c.items.push_back({args[0], args[1], args[4]});
                    } else if (args.size() != 3 || !action.add(args[0], args[1], args[2]))
                        return fail("动作参数无效");
                }
                if (!closed)
                    return fail("指令块未闭合");
                if (c.op == Op::Select && c.items.empty())
                    return fail("选择框没有选项");
                if (c.op == Op::Message && c.text.empty())
                    return fail("消息为空");
                if (c.op == Op::Motion || c.op == Op::MsgMotion) {
                    action.interval = c.n;
                    action.size = c.m;
                    if (!action.finalize() || !actions.emplace(c.a, std::move(action)).second)
                        return fail("动作重复或缺少结束帧");
                }
            }
            code.push_back(std::move(c));
        }
        if (code.empty() || code.back().op != Op::Exit)
            return fail("缺少 ExitScp");
        for (auto &[label, pos] : labels)
            if (pos >= code.size())
                return fail("标签没有目标");
        return link();
    }
};
} // namespace e3
