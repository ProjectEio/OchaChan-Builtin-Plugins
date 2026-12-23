#pragma once
#include "canvas.hpp"
#include <random>

namespace pygame {
struct Machine : Canvas {
    struct Key {
        int type, key;
    };
    vector<Key> events;
    unordered_set<int> pressed;
    unordered_map<string, Value> vars;
    mt19937 random{random_device{}()};
    int fps = 60, budget = 0;
    bool stopped = false, entered = false;
    static constexpr int down = 768, up = 769;
    static constexpr int leftKey = 1073741904, rightKey = 1073741903, upKey = 1073741906,
                         downKey = 1073741905;
    Value invalid(const string &why) {
        fail(why);
        return {};
    }
    Value field(const Value &v, const string &key) {
        if (v.type == Value::Event) {
            if (key == "type")
                return v.items[0];
            if (key == "key")
                return v.items[1];
        }
        if (!v.rect)
            return invalid("无此属性 " + key);
        auto &r = *v.rect;
        if (key == "x" || key == "left")
            return r.x;
        if (key == "y" || key == "top")
            return r.y;
        if (key == "right")
            return r.x + r.w;
        if (key == "bottom")
            return r.y + r.h;
        if (key == "width" || key == "w")
            return r.w;
        if (key == "height" || key == "h")
            return r.h;
        if (key == "centerx")
            return r.x + r.w / 2;
        if (key == "centery")
            return r.y + r.h / 2;
        if (key == "center")
            return Value{double(r.x + r.w / 2), double(r.y + r.h / 2)};
        if (key == "topleft")
            return Value{double(r.x), double(r.y)};
        return invalid("未知矩形属性 " + key);
    }
    Value lookup(const string &s) {
        auto it = vars.find(s);
        if (it != vars.end())
            return it->second;
        static const unordered_map<string, int> constants = {{"True", 1},
                                                             {"False", 0},
                                                             {"pygame.QUIT", 256},
                                                             {"pygame.KEYDOWN", down},
                                                             {"pygame.KEYUP", up},
                                                             {"pygame.K_UP", upKey},
                                                             {"pygame.K_DOWN", downKey},
                                                             {"pygame.K_LEFT", leftKey},
                                                             {"pygame.K_RIGHT", rightKey},
                                                             {"pygame.K_a", 'a'},
                                                             {"pygame.K_d", 'd'},
                                                             {"pygame.K_w", 'w'},
                                                             {"pygame.K_s", 's'},
                                                             {"pygame.K_SPACE", 32},
                                                             {"pygame.K_RETURN", 13}};
        auto c = constants.find(s);
        if (c != constants.end())
            return c->second;
        auto dot = s.find('.');
        if (dot != string::npos) {
            auto parent = vars.find(s.substr(0, dot));
            if (parent != vars.end())
                return field(parent->second, s.substr(dot + 1));
        }
        return invalid("未定义变量 " + s);
    }
    void assign(const string &s, Value v) {
        auto dot = s.find('.');
        if (dot == string::npos) {
            if (v.type == Value::Number && (!isfinite(v.n) || abs(v.n) > 1e12)) {
                fail("数值超出范围");
                return;
            }
            vars[s] = std::move(v);
            return;
        }
        auto object = lookup(s.substr(0, dot));
        if (!object.rect) {
            fail("不是矩形 " + s);
            return;
        }
        auto &r = *object.rect;
        string k = s.substr(dot + 1);
        if ((k == "center" || k == "topleft") && v.items.size() == 2) {
            r.x = integer(v.items[0]) - (k == "center" ? r.w / 2 : 0);
            r.y = integer(v.items[1]) - (k == "center" ? r.h / 2 : 0);
        } else if (k == "left" || k == "x")
            r.x = num(v);
        else if (k == "top" || k == "y")
            r.y = num(v);
        else if (k == "width" || k == "w")
            r.w = num(v);
        else if (k == "height" || k == "h")
            r.h = num(v);
        else if (k == "right")
            r.x = num(v) - r.w;
        else if (k == "bottom")
            r.y = num(v) - r.h;
        else if (k == "centerx")
            r.x = num(v) - r.w / 2;
        else if (k == "centery")
            r.y = num(v) - r.h / 2;
        else
            fail("不支持的赋值 " + s);
    }
    Value binary(const string &op, const Value &a, const Value &b) {
        if (a.type != Value::Number || b.type != Value::Number)
            return invalid("需要数值运算");
        auto x = a.n, y = b.n;
        if (op == "+")
            return x + y;
        if (op == "-")
            return x - y;
        if (op == "*")
            return x * y;
        if (op == "/" && y)
            return x / y;
        if (op == "//" && y)
            return floor(x / y);
        if (op == "%" && y)
            return x - floor(x / y) * y;
        if (op == "==")
            return x == y;
        if (op == "!=")
            return x != y;
        if (op == ">=")
            return x >= y;
        if (op == "<=")
            return x <= y;
        if (op == ">")
            return x > y;
        if (op == "<")
            return x < y;
        if (op == "and")
            return x && y;
        if (op == "or")
            return x || y;
        return invalid("无效运算 " + op);
    }
    Value call(const string &fn, const vector<Value> &a, int depth) {
        auto n = a.size();
        auto it = functions.find(fn);
        if (it != functions.end() && !n) {
            auto &body = code[it->second];
            execute(it->second + 1, body.end, depth + 1);
            return {};
        }
        if (fn == "pygame.display.set_mode" && n == 1 && a[0].items.size() == 2) {
            int w = integer(a[0].items[0]), h = integer(a[0].items[1]);
            if (out.width || w < 1 || h < 1 || w > 4096 || h > 4096 || w * h > 4194304 ||
                !out.resize(w, h))
                return invalid("无效的显示尺寸");
            return Value(Value::Display);
        }
        if (fn == "pygame.time.Clock" && !n)
            return Value(Value::Clock);
        if (fn == "pygame.Rect") {
            if (n == 4)
                return Value(Rect{num(a[0]), num(a[1]), num(a[2]), num(a[3])});
            if (n == 1)
                return Value(asRect(a[0]));
        }
        if (fn == "pygame.Color" && n == 1) {
            color(a[0]);
            return a[0];
        }
        if (fn == "pygame.key.get_pressed" && !n)
            return Value(Value::Keys);
        if (fn == "pygame.key.name" && n == 1)
            return Value(to_string(a[0].n));
        if (fn == "random.choice" && n == 1 && !a[0].items.empty())
            return a[0].items[uniform_int_distribution<size_t>(0, a[0].items.size() - 1)(random)];
        if (fn.starts_with("pygame.draw."))
            return draw(fn.substr(12), a);
        if ((fn == "pygame.display.flip" || fn == "pygame.display.update") && !n) {
            flipped = true;
            return {};
        }
        if (fn == "exit" || fn == "sys.exit" || fn == "pygame.quit") {
            stopped = true;
            return {};
        }
        if (fn == "pygame.init" || fn == "pygame.display.set_caption" || fn == "print" ||
            fn == "asyncio.run" || (fn == "asyncio.sleep" && n == 1 && !a[0].n))
            return {};
        if (fn == "abs" && n == 1)
            return abs(a[0].n);
        if (fn == "int" && n == 1)
            return num(a[0]);
        if (fn == "min" && n == 2)
            return min(a[0].n, a[1].n);
        if (fn == "max" && n == 2)
            return max(a[0].n, a[1].n);
        auto dot = fn.find('.');
        if (dot != string::npos) {
            auto object = lookup(fn.substr(0, dot));
            auto method = fn.substr(dot + 1);
            if (object.type == Value::Display) {
                if (method == "fill" && n == 1) {
                    shape({0, 0, int(out.width), int(out.height)}, color(a[0]), false);
                    return {};
                }
                if (method == "get_rect" && !n)
                    return Value(Rect{0, 0, int(out.width), int(out.height)});
                if (method == "get_width" && !n)
                    return out.width;
                if (method == "get_height" && !n)
                    return out.height;
            } else if (object.type == Value::Clock && method == "tick" && n == 1) {
                fps = num(a[0]);
                if (fps < 1 || fps > 240)
                    return invalid("帧率超出范围");
                return 1000. / fps;
            } else if (object.rect) {
                if (method == "colliderect" && n == 1)
                    return object.rect->hit(asRect(a[0]));
                if (method == "collidepoint" && n == 2)
                    return object.rect->hit({num(a[0]), num(a[1]), 1, 1});
                if (method == "move_ip" && n == 2) {
                    object.rect->x = integer(double(object.rect->x) + num(a[0]));
                    object.rect->y = integer(double(object.rect->y) + num(a[1]));
                    return {};
                }
            }
        }
        return invalid("无法执行 " + fn);
    }
    Value eval(const Expr &e, int depth) {
        if (!error.empty() || depth > 64 || --budget < 0)
            return invalid("表达式执行超限");
        auto &op = e.op;
        if (op.empty())
            return invalid("缺少表达式");
        if (op == "or" || op == "and") {
            auto a = eval(e.args[0], depth + 1);
            if ((op == "or") == bool(a.n))
                return a;
            return eval(e.args[1], depth + 1);
        }
        vector<Value> a;
        for (auto &arg : e.args) {
            a.push_back(eval(arg, depth + 1));
            if (!error.empty())
                return {};
        }
        if (op == "tuple") {
            Value result(Value::Tuple);
            for (auto &v : a) {
                if (v.type != Value::Number)
                    return invalid("元组仅支持数值");
                result.items.push_back(v.n);
            }
            return result;
        }
        if (op.starts_with("call:"))
            return call(op.substr(5), a, depth);
        if (op.starts_with("field:"))
            return field(a[0], op.substr(6));
        if (op.starts_with("index:")) {
            auto value = lookup(op.substr(6));
            if (a[0].type != Value::Number || !isfinite(a[0].n) || abs(a[0].n) > 2147483647.)
                return invalid("无效按键或索引");
            int index = int(a[0].n);
            if (value.type == Value::Keys)
                return pressed.count(index) > 0;
            if (index >= 0 && size_t(index) < value.items.size())
                return value.items[index];
            return invalid("索引越界");
        }
        if (op == "unary-")
            return -a[0].n;
        if (op == "unary+")
            return a[0].n;
        if (op == "unarynot")
            return !a[0].n;
        if (a.size() == 2)
            return binary(op, a[0], a[1]);
        if (op[0] == '\'' || op[0] == '"')
            return Value(op.substr(1, op.size() - 2));
        if (isdigit((unsigned char)op[0])) {
            char *end = nullptr;
            double n = strtod(op.c_str(), &end);
            if (*end || !isfinite(n))
                return invalid("无效数字 " + op);
            return n;
        }
        return lookup(op);
    }
    void execute(size_t begin, size_t end, int depth) {
        if (depth > 40) {
            fail("调用层数超限");
            return;
        }
        bool branch = false;
        for (size_t i = begin; i < end && !stopped && error.empty();) {
            const auto &line = code[i];
            row = line.row;
            if (--budget < 0) {
                fail("脚本执行量超限");
                return;
            }
            const auto &op = line.op;
            if (op == "while") {
                entered = true;
                return;
            }
            if (op == "def") {
                i = line.end;
                continue;
            }
            if (op == "events") {
                for (auto event : events) {
                    Value v(Value::Event);
                    v.items = {double(event.type), double(event.key)};
                    vars[line.name] = v;
                    execute(i + 1, line.end, depth + 1);
                    if (!error.empty() || stopped)
                        return;
                }
                i = line.end;
                continue;
            }
            if (op == "if" || op == "elif" || op == "else") {
                if (op == "if")
                    branch = false;
                if (!branch && (op == "else" || eval(line.value, depth + 1).n)) {
                    branch = true;
                    execute(i + 1, line.end, depth + 1);
                }
                i = line.end;
                continue;
            }
            if (op != "import" && op != "global") {
                auto v = eval(line.value, depth + 1);
                if (!error.empty())
                    return;
                if (op != "eval") {
                    if (op != "=")
                        v = binary(op.substr(0, 1), lookup(line.name), v);
                    assign(line.name, std::move(v));
                }
            }
            ++i;
        }
    }
    bool step() {
        if (!error.empty())
            return false;
        budget = 30000;
        pixelsLeft = 20000000;
        drawn = flipped = false;
        if (!eval(code[loop].value, 0).n)
            stopped = true;
        if (!stopped)
            execute(loop + 1, code[loop].end, 0);
        events.clear();
        return error.empty() && (stopped || (drawn && flipped) || fail("当前帧未绘制或提交画面"));
    }
    bool open(const string &src) {
        if (!compile(src))
            return false;
        budget = 30000;
        pixelsLeft = 20000000;
        execute(0, code.size(), 0);
        if (!entered || !out.width || stopped)
            return fail("未到达显示窗口和主循环");
        return step() && !stopped;
    }
    void key(int k, bool active) {
        if (!k || events.size() >= 128)
            return;
        bool changed = active ? pressed.insert(k).second : pressed.erase(k) > 0;
        if (changed)
            events.push_back({active ? down : up, k});
    }
};
} // namespace pygame
