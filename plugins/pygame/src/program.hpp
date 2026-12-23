#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
#include <cstdlib>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <string>
#include <vector>

// Restricted Python syntax for frame-driven Pygame programs. The parser does
// not load Python modules, run a host interpreter or evaluate native code.
namespace pygame {
using namespace std;
struct Expr {
    string op;
    vector<Expr> args;
};
struct Line {
    int indent = 0, row = 0;
    string op, name;
    Expr value;
    size_t end = 0;
};
inline string trim(const string &s) {
    auto a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
    return a == string::npos ? "" : s.substr(a, b - a + 1);
}
struct Program {
    vector<Line> code;
    unordered_map<string, size_t> functions;
    vector<string> tokens;
    size_t pos = 0, loop = string::npos;
    string error;
    int row = 0;
    bool imported = false, keys = false;
    bool fail(const string &reason) {
        if (error.empty())
            error = "第 " + to_string(row) + " 行 " + reason;
        return false;
    }
    static bool name(const string &s) {
        return !s.empty() && (isalpha((unsigned char)s[0]) || s[0] == '_');
    }
    bool tokenize(const string &s) {
        tokens.clear();
        pos = 0;
        for (size_t i = 0; i < s.size();) {
            auto c = s[i];
            if (isspace((unsigned char)c)) {
                ++i;
                continue;
            }
            if (c == '#')
                break;
            if (tokens.size() >= 192)
                return fail("表达式过长");
            size_t a = i++;
            if (c == '\'' || c == '"') {
                while (i < s.size() && s[i] != c)
                    ++i;
                if (i == s.size())
                    return fail("字符串未结束");
                ++i;
            } else if (isalnum((unsigned char)c) || c == '_') {
                while (i < s.size() && (isalnum((unsigned char)s[i]) || s[i] == '_' || s[i] == '.'))
                    ++i;
            } else if (i < s.size() &&
                       ((s[i] == '=' && string("+-*/%!=<>").find(c) != string::npos) ||
                        (s[i] == '/' && c == '/')))
                ++i;
            tokens.push_back(s.substr(a, i - a));
        }
        return true;
    }
    string look(size_t d = 0) const { return pos + d < tokens.size() ? tokens[pos + d] : ""; }
    string next() { return pos < tokens.size() ? tokens[pos++] : ""; }
    bool match(const char *s) {
        if (look() != s)
            return false;
        ++pos;
        return true;
    }
    static int precedence(const string &s) {
        if (s == "or")
            return 1;
        if (s == "and")
            return 2;
        if (s == "==" || s == "!=" || s == "<" || s == "<=" || s == ">" || s == ">=")
            return 3;
        if (s == "+" || s == "-")
            return 4;
        if (s == "*" || s == "/" || s == "//" || s == "%")
            return 5;
        return 0;
    }
    Expr expr(int minPrec = 1, int depth = 0) {
        if (depth > 26 || pos >= tokens.size()) {
            fail("表达式错误");
            return {};
        }
        string t = next();
        Expr e{t, {}};
        if (t == "-" || t == "+" || t == "not") {
            e.op = "unary" + t;
            e.args.push_back(expr(t == "not" ? 3 : 6, depth + 1));
        } else if (t == "(" || t == "[" || (name(t) && match("("))) {
            bool tuple = t == "(" || t == "[", comma = false;
            auto close = t == "[" ? "]" : ")";
            e.op = tuple ? "tuple" : "call:" + t;
            if (!match(close)) {
                do {
                    e.args.push_back(expr(1, depth + 1));
                    if (match(close))
                        break;
                    if (!match(",")) {
                        fail("缺少括号或逗号");
                        return {};
                    }
                    comma = true;
                } while (!match(close));
            }
            if (tuple && !comma && e.args.size() == 1) {
                Expr inner = std::move(e.args[0]);
                e = std::move(inner);
            }
            if (match(".")) {
                auto field = next();
                if (!name(field)) {
                    fail("无效属性");
                    return {};
                }
                Expr fieldExpr{"field:" + field, {}};
                fieldExpr.args.push_back(std::move(e));
                e = std::move(fieldExpr);
            }
        } else if (name(t) && match("[")) {
            e.op = "index:" + t;
            e.args.push_back(expr(1, depth + 1));
            if (!match("]"))
                fail("缺少右方括号");
        } else if (!name(t) && !isdigit((unsigned char)t[0]) && t[0] != '"' && t[0] != '\'')
            fail("不支持的符号 " + t);
        while (error.empty() && precedence(look()) >= minPrec) {
            auto op = next();
            Expr binary{op, {}};
            binary.args.push_back(std::move(e));
            binary.args.push_back(expr(precedence(op) + 1, depth + 1));
            e = std::move(binary);
        }
        return e;
    }
    bool parseLine(int indent) {
        Line line;
        line.row = row;
        line.indent = indent;
        bool suite = false;
        if (match("import")) {
            do {
                string lib = next();
                if (lib == "pygame")
                    imported = true;
                else if (lib != "asyncio" && lib != "sys" && lib != "random")
                    return fail("不支持的模块 " + lib);
            } while (match(","));
            line.op = "import";
        } else if (match("global")) {
            do {
                if (!name(next()))
                    return fail("变量声明错误");
            } while (match(","));
            line.op = "global";
        } else if (match("def") || (match("async") && match("def"))) {
            line.op = "def";
            line.name = next();
            if (indent || !name(line.name) || !match("(") || !match(")") ||
                functions.count(line.name))
                return fail("仅支持无参函数");
            functions[line.name] = code.size();
            suite = true;
        } else if (match("for")) {
            line.op = "events";
            line.name = next();
            if (!name(line.name) || !match("in") || !match("pygame.event.get") || !match("(") ||
                !match(")"))
                return fail("仅支持游戏事件循环");
            suite = true;
        } else if (look() == "while" || look() == "if" || look() == "elif" || look() == "else") {
            line.op = next();
            if (line.op == "while") {
                if (loop != string::npos)
                    return fail("包含多个主循环");
                loop = code.size();
            }
            if (line.op != "else")
                line.value = expr();
            suite = true;
        } else {
            match("await");
            if (name(look()) && (look(1) == "=" || look(1) == "+=" || look(1) == "-=" ||
                                 look(1) == "*=" || look(1) == "/=" || look(1) == "%=")) {
                line.name = next();
                line.op = next();
            } else
                line.op = "eval";
            line.value = expr();
        }
        if (suite && !match(":"))
            return fail("代码块缺少冒号");
        if (pos != tokens.size())
            return fail("未实现的语句 " + look());
        code.push_back(std::move(line));
        return error.empty();
    }
    bool validate(const Expr &e) {
        if (e.op.starts_with("call:")) {
            static const unordered_set<string> allowed = {"pygame.init",
                                                          "pygame.quit",
                                                          "pygame.time.Clock",
                                                          "pygame.display.set_mode",
                                                          "pygame.display.set_caption",
                                                          "pygame.display.flip",
                                                          "pygame.display.update",
                                                          "pygame.Rect",
                                                          "pygame.Color",
                                                          "pygame.draw.rect",
                                                          "pygame.draw.ellipse",
                                                          "pygame.draw.line",
                                                          "pygame.draw.aaline",
                                                          "pygame.draw.circle",
                                                          "pygame.key.name",
                                                          "pygame.key.get_pressed",
                                                          "random.choice",
                                                          "exit",
                                                          "sys.exit",
                                                          "asyncio.run",
                                                          "asyncio.sleep",
                                                          "print",
                                                          "abs",
                                                          "int",
                                                          "min",
                                                          "max"};
            string fn = e.op.substr(5);
            auto dot = fn.rfind('.');
            static const unordered_set<string> methods = {"fill",         "get_rect", "get_width",
                                                          "get_height",   "tick",     "colliderect",
                                                          "collidepoint", "move_ip"};
            if (!allowed.count(fn) && !functions.count(fn) &&
                (dot == string::npos || !methods.count(fn.substr(dot + 1))))
                return fail("未实现的调用 " + fn);
            if (fn == "pygame.key.get_pressed")
                keys = true;
        }
        if (e.op.starts_with("pygame.K_")) {
            static const unordered_set<string> supported = {
                "pygame.K_UP",    "pygame.K_DOWN",  "pygame.K_LEFT", "pygame.K_RIGHT",
                "pygame.K_w",     "pygame.K_s",     "pygame.K_a",    "pygame.K_d",
                "pygame.K_SPACE", "pygame.K_RETURN"};
            if (!supported.count(e.op))
                return fail("未实现的按键 " + e.op);
            keys = true;
        }
        for (auto &arg : e.args)
            if (!validate(arg))
                return false;
        return true;
    }
    bool compile(const string &source) {
        if (source.size() > (256u << 10) || source.find('\0') != string::npos)
            return fail("源文件不可读取");
        for (size_t i = source.starts_with("\xef\xbb\xbf") ? 3 : 0; i < source.size();) {
            auto end = source.find('\n', i);
            auto s = source.substr(i, end - i);
            ++row;
            int indent = 0;
            for (auto c : s) {
                if (c == ' ')
                    ++indent;
                else if (c == '\t')
                    indent = (indent / 8 + 1) * 8;
                else
                    break;
            }
            if (indent > 128 || s.size() > 2048 || code.size() > 4096)
                return fail("脚本过长");
            if (!tokenize(s) || (!tokens.empty() && !parseLine(indent)))
                return false;
            i = end == string::npos ? source.size() : end + 1;
        }
        if (!imported || loop == string::npos)
            return fail("缺少 Pygame 初始化或主循环");
        vector<size_t> suites;
        for (size_t i = 0; i < code.size(); ++i) {
            auto &line = code[i];
            row = line.row;
            while (!suites.empty() && code[suites.back()].indent >= line.indent) {
                code[suites.back()].end = i;
                suites.pop_back();
            }
            if (!validate(line.value))
                return false;
            if (suites.empty() ? line.indent != 0 : code[suites.back() + 1].indent != line.indent)
                return fail("缩进错误");
            auto &op = line.op;
            if (op == "def" || op == "if" || op == "elif" || op == "else" || op == "events" ||
                op == "while") {
                if (i + 1 == code.size() || code[i + 1].indent <= line.indent)
                    return fail("代码块为空");
                suites.push_back(i);
            }
            line.end = code.size();
        }
        return keys || fail("缺少支持的玩家输入");
    }
};
} // namespace pygame
