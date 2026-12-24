#pragma once
#include "source.hpp"

namespace flyingshine {
struct Compiler : Source {
    static bool validAsset(const string &key, initializer_list<string_view> types) {
        auto pos = key.rfind('.');
        auto stem = key.substr(0, pos);
        replace(stem.begin(), stem.end(), '-', '_');
        if (!identifier(stem))
            return false;
        if (pos == string::npos)
            return true;
        auto ext = string_view(key).substr(pos);
        return std::find(types.begin(), types.end(), ext) != types.end();
    }
    static bool textLine(string_view line, string_view word) {
        if (line.empty() || string_view("@:$;\\%>").find(line.front()) != string_view::npos)
            return false;
        if (word.size() < 2)
            return true;
        // Keep an unknown opcode followed by numeric operands out of the text buffer.
        if (any_of(word.begin(), word.end(), [](unsigned char c) {
                return (c < 'A' || c > 'Z') && (c < '0' || c > '9') && c != '_';
            }))
            return true;
        auto more = trim(line.substr(word.size()));
        if (more.empty() || more.find_first_of("$=0123456789") != more.npos)
            return false;
        if (more.find_first_of(".,!?\"'") != more.npos || more.ends_with("---"))
            return true;
        return more.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ \t") == more.npos &&
               words(more).size() >= 3;
    }
    static bool menu(Instruction &ins, const vector<string> &w, const vector<Row> &rows,
                     size_t &i) {
        if (w.size() < 4 || w.size() > 10 || (w[1] != "0" && w[1] != "1"))
            return false;
        size_t n = w.size() - 2;
        bool prompt = w[1] == "1";
        if (rows.size() - i - 1 < n + prompt)
            return false;
        ins.op = Op::Choice;
        if (prompt) {
            ins.name = rows[++i].text;
            if (ins.name.empty() || ins.name.size() > 1024)
                return false;
        }
        for (size_t j = 0; j < n; ++j) {
            if (w[2 + j] != "1")
                return false;
            string_view row = rows[++i].text;
            if (row.starts_with("　・"))
                row.remove_prefix(string_view("　・").size());
            else if (row.starts_with("・"))
                row.remove_prefix(string_view("・").size());
            else if (row.starts_with('-'))
                row.remove_prefix(1);
            else
                return false;
            row = trim(row);
            if (row.empty() || row.size() > 512)
                return false;
            ins.options.emplace_back(row);
        }
        return true;
    }
    static bool condition(const vector<string> &w, Instruction &ins) {
        static constexpr string_view ops[] = {"==", "!=", ">", "<", ">=", "<="};
        if (w.size() < 5 || !number(w[3], ins.a))
            return false;
        auto it = std::find(begin(ops), end(ops), w[2]);
        if (it == end(ops))
            return false;
        ins.b = int(it - begin(ops));
        ins.name = lower(w[1]);
        return true;
    }
    static bool window(const vector<string> &w, Instruction &ins) {
        if (w.size() != 7 || w[1] != "0" || w[3] != "0" || w[4] != "0" || w[5] != "640" ||
            w[6] != "480")
            return false;
        static const map<string, Window> names{
            {"NOVEL", Window::Novel}, {"SINARIO", Window::Scenario}, {"DEMO", Window::Demo},
            {"MOVIE", Window::Movie}, {"TITLE", Window::Title},      {"KAISOU", Window::Replay}};
        auto it = names.find(w[2]);
        if (it == names.end())
            return false;
        ins.op = Op::Window;
        ins.a = int(it->second);
        return true;
    }
    static bool graphic(Instruction &ins, const vector<string> &w) {
        auto &cmd = w[0];
        if (w.size() < 2 || !number(w[1], ins.a) || ins.a < 0 || ins.a > 31)
            return false;
        if (cmd == "GL") {
            ins.op = Op::Graphic;
            if (w.size() == 2)
                return true; // select a loaded layer, no change of file
            if (w.size() != 3 && !(w.size() == 5 && w[3] == "1" && w[4] == "0"))
                return false;
            if (w[2] == "0") {
                ins.b = 1;
                return w.size() == 3;
            }
            ins.name = lower(w[2]);
            return validAsset(ins.name, {".png", ".jpg", ".jpeg", ".bmp"});
        }
        if (cmd == "GP") {
            ins.op = Op::Position;
            return w.size() >= 3 && (w.size() <= 4 || (w.size() == 5 && w[4] == "0")) &&
                   coordinate(w[2], ins.b) && (w.size() == 3 || coordinate(w[3], ins.c));
        }
        if (cmd == "CIN") {
            ins.op = Op::Move;
            return w.size() == 6 && coordinate(w[2], ins.b) && coordinate(w[3], ins.c) &&
                   coordinate(w[4], ins.d) && coordinate(w[5], ins.e);
        }
        ins.op = cmd == "GS" ? Op::Visible : cmd == "GI" ? Op::Show : Op::Hide;
        return w.size() == 3 && number(w[2], ins.b) && ins.b >= 0 &&
               (cmd == "GS" ? ins.b <= 1
                            : (ins.b <= 1 || ins.b == 3 || ins.b == 4 || ins.b == 5 || ins.b == 7 ||
                               ins.b == 8));
    }
    static bool audio(Instruction &ins, const vector<string> &w) {
        if (w.size() < 2 || !number(w[1], ins.a) || ins.a < 0 || ins.a > 3)
            return false;
        if (w[0] == "WVS" || (w.size() == 2 && ins.a == 0)) {
            ins.op = Op::Stop;
            if (w.size() == 2)
                return true;
            if (w.size() == 5 && ins.a == 2 && w[4] == "0") {
                ins.name = lower(w[2]);
                return validAsset(ins.name, {".wav", ".ogg"}) && number(w[3], ins.b) &&
                       ins.b >= 0 && ins.b <= 4;
            }
            if (w.size() != 3 && !(w.size() == 4 && w[3] == "1"))
                return false;
            return number(w[2], ins.b) && ins.b >= 0 && ins.b <= 2;
        }
        if (w.size() < 3 || w.size() > 6)
            return false;
        ins.op = Op::Audio;
        ins.name = lower(w[2]);
        if (!validAsset(ins.name, {".wav", ".ogg"}))
            return false;
        if (w.size() > 3 && (!number(w[3], ins.b) || ins.b < 0 || ins.b > (ins.a == 2 ? 4 : 1)))
            return false;
        if (w.size() > 4 && (!number(w[4], ins.c) || ins.c < 0 || ins.c > 1))
            return false;
        if (w.size() > 5 && (!number(w[5], ins.d) || ins.d < 0 || ins.d > 1))
            return false;
        if (ins.a == 0)
            return w.size() == 3 || (w.size() == 5 && ins.b == 1 && !ins.c);
        if (ins.a == 1)
            return w.size() >= 5 && !ins.c && !ins.d;
        if (ins.a == 2)
            return !ins.d;
        return w.size() >= 5 && !ins.c;
    }

    bool compile(const string &name) {
        auto it = std::find(scripts.begin(), scripts.end(), name);
        if (it == scripts.end() || offsets.at(name) != SIZE_MAX)
            return fail("源文件重复或未登记");
        unsigned file = unsigned(it - scripts.begin());
        offsets.at(name) = code.size();
        vector<Row> rows;
        if (!lines(name, rows))
            return false;
        map<string, size_t> labels;
        vector<pair<size_t, string>> jumps;
        auto put = [&](Instruction ins) {
            ins.file = file;
            ins.line = row;
            code.push_back(std::move(ins));
        };
        for (size_t i = 0; i < rows.size(); ++i) {
            row = rows[i].number;
            if (code.size() >= 420000)
                return fail("指令过多");
            string_view text = rows[i].text;
            auto w = words(text);
            if (w.empty())
                return fail("缺少指令");
            size_t guard = SIZE_MAX;
            if (w[0] == "IF") {
                Instruction pred(Op::Unless);
                if (!condition(w, pred) || !variables.contains(pred.name))
                    return fail("条件表达式无效");
                if (w[4] == "JMP") {
                    if (w.size() != 6 || !identifier(w[5]))
                        return fail("条件跳转无效");
                    pred.op = Op::Conditional;
                    jumps.emplace_back(code.size(), lower(w[5]));
                    put(std::move(pred));
                    continue;
                }
                for (int k = 0; k < 4; ++k)
                    text = trim(text.substr(w[k].size()));
                w = words(text);
                if (w.empty() || w[0] == "IF" || w[0] == "CSQ" || w[0].starts_with(':'))
                    return fail("条件后缺少单行指令");
                guard = code.size();
                put(std::move(pred));
            }
            string cmd = w[0];
            if (cmd.starts_with(':')) {
                string key = lower(cmd.substr(1));
                if (w.size() != 1 || !identifier(key) || !labels.emplace(key, code.size()).second)
                    return fail("标签无效或重复");
                continue;
            }
            // Single digit channels and layers occur adjacent to an operand.
            if (w.size() == 2 && (cmd == "GS" || cmd == "WVS") && w[1].size() == 2 &&
                w[1][0] >= '0' && w[1][0] <= '9' && w[1][1] >= '0' && w[1][1] <= '1') {
                auto v = w[1];
                w[1].resize(1);
                w.push_back(v.substr(1));
            } else if (w.size() == 2 && cmd == "WVP" && w[1].size() > 1 && w[1][0] == '0' &&
                       ((w[1][1] >= 'a' && w[1][1] <= 'z') || (w[1][1] >= 'A' && w[1][1] <= 'Z'))) {
                auto v = w[1];
                w[1].resize(1);
                w.push_back(v.substr(1));
            }
            size_t n = w.size();
            Instruction ins(Op::Text);
            bool ok = true;
            auto arg = [&](size_t j, int &v, int lo, int hi) {
                return j < n && number(w[j], v) && v >= lo && v <= hi;
            };
            if (cmd == ">" && n > 1) {
                // Preserve the original indentation after the newline.
                ins.op = Op::Break;
                ins.name = text.substr(1);
            } else if (cmd == "TP" || cmd == "TL" || cmd == ">" || cmd == "TC") {
                ins.op = cmd == "TP"   ? Op::Page
                         : cmd == "TL" ? Op::Line
                         : cmd == "TC" ? Op::Clear
                                       : Op::Break;
                ok = n == 1;
            } else if (cmd == "CSQ")
                ok = menu(ins, w, rows, i);
            else if (cmd == "CALL" || cmd == "JF") {
                if (n != 2 || !linkFile(w[1]))
                    return fail("脚本调用无效");
                ins.op = cmd == "CALL" ? Op::Call : Op::File;
                ins.name = lower(w[1]) + ".dsf";
            } else if (cmd == "RET") {
                ins.op = Op::Return;
                ok = n == 1;
            } else if (cmd == "JMP") {
                if (n != 2 || !identifier(w[1]))
                    return fail("跳转无效");
                ins.op = Op::Jump;
                jumps.emplace_back(code.size(), lower(w[1]));
            } else if (cmd[0] == '$') {
                ins.name = lower(cmd);
                if (n != 3 || !variables.contains(ins.name) || !number(w[2], ins.a))
                    return fail("变量或赋值无效");
                if (w[1] == "=")
                    ins.op = Op::Assign;
                else if (w[1] == "+")
                    ins.op = Op::Add;
                else if (w[1] == "-")
                    ins.op = Op::Subtract;
                else
                    return fail("不支持的变量运算");
            } else if (cmd == "WOPEN") {
                ok = window(w, ins);
                if (ok && ins.a == int(Window::Title)) {
                    title = true;
                    if (i + 1 != rows.size())
                        return fail("标题窗口后的指令无效");
                }
            } else if (cmd == "WCLOSE") {
                ins.op = Op::Close;
                ok = n == 2 && w[1] == "0";
            } else if (cmd == "GL" || cmd == "GP" || cmd == "GS" || cmd == "GI" || cmd == "GO" ||
                       cmd == "CIN") {
                ok = graphic(ins, w);
            } else if (cmd == "WVP" || cmd == "WVS")
                ok = audio(ins, w);
            else if (cmd == "TS" || cmd == "TWS" || cmd == "FSZ" || cmd == "CR" || cmd == "AL") {
                if (cmd == "TS") {
                    ins.op = Op::TextMode;
                    ok = arg(1, ins.a, 0, 3);
                }
                if (cmd == "TWS") {
                    ins.op = Op::Box;
                    ok = arg(1, ins.a, 0, 7) && (ins.a < 2 || ins.a == 7);
                }
                if (cmd == "FSZ") {
                    ins.op = Op::Font;
                    ok = arg(1, ins.a, 8, 96);
                }
                if (cmd == "CR") {
                    ins.op = Op::Run;
                    ok = arg(1, ins.a, 0, 4);
                }
                if (cmd == "AL") {
                    ins.op = Op::Frame;
                    ok = arg(1, ins.a, 0, 30);
                }
                ok = ok && n == 2;
            } else if (cmd == "WT") {
                ins.op = Op::Hold;
                ok = arg(1, ins.a, 1, 60000) && (n == 2 || (n == 3 && arg(2, ins.b, 0, 1)));
            } else if (cmd == "SEF") {
                static const set<int> effects{0,   2,   10,  11,  52,  54,  55, 99,
                                              100, 101, 109, 110, 152, 153, 155};
                ins.op = Op::Transition;
                ok = arg(1, ins.a, 0, 255) && effects.contains(ins.a) &&
                     (n == 2 || (n == 3 && arg(2, ins.b, 0, 9)));
            } else if (cmd == "MVP") {
                ins.op = Op::Movie;
                if (n > 1)
                    ins.name = lower(w[1]);
                ok = (n == 2 || (n == 3 && arg(2, ins.a, 0, 1))) &&
                     validAsset(ins.name, {".avi", ".mpg", ".mpeg"});
            } else if (cmd == "MVS") {
                ins.op = Op::EndMovie;
                ok = n == 1;
            } else {
                if (!textLine(text, cmd))
                    return fail("未知指令");
                ins.name = text;
            }
            if (!ok)
                return fail("无效参数 " + cmd.substr(0, 24));
            put(std::move(ins));
            if (guard != SIZE_MAX)
                code[guard].target = code.size();
        }
        if (code.size() == offsets.at(name))
            return fail("脚本为空");
        auto &last = code.back();
        // Some source files retain a full-width section label after
        // the final RET. It is outside the executable subroutine.
        if (last.op == Op::Text && last.name.starts_with("＊") &&
            code.size() > offsets.at(name) + 1 && code[code.size() - 2].op == Op::Return &&
            none_of(labels.begin(), labels.end(),
                    [&](auto &v) { return v.second >= code.size() - 1; }))
            code.back().op = Op::Boundary;
        else if (last.op == Op::Call)
            put(Instruction(Op::Boundary));
        else if (last.op != Op::Return && last.op != Op::Jump && last.op != Op::File &&
                 !(last.op == Op::Window &&
                   (last.a == int(Window::Title) || last.a == int(Window::Replay))))
            return fail("脚本没有结束指令");
        for (auto &[i, key] : jumps) {
            auto dest = labels.find(key);
            if (dest == labels.end() || dest->second == code.size()) {
                locate(code[i]);
                return fail("缺少跳转目标 " + key);
            }
            code[i].target = dest->second;
        }
        return true;
    }
};
} // namespace flyingshine
