#pragma once
#include "hgo.hpp"

namespace activesoft {
struct Value {
    int32_t number = 0;
    string text, variable;
    bool isString = false;
    Value() = default;
    Value(int32_t data) : number(data) {}
    Value(string data) : text(std::move(data)), isString(true) {}
    bool test() const { return isString ? !text.empty() : number != 0; }
    string str() const { return isString ? text : to_string(number); }
};
struct Frame {
    const Unit *module = nullptr;
    u32 pc = 0, end = 0;
    bool resumeExpression = false;
    unordered_map<string, Value> locals;
    vector<Value> params, stack;
    size_t cursor = 0;
    u32 menu = absent, stop = absent;
    u32 leftClick = absent, rightClick = absent;
    Value result;
    bool assigned = false;
    Frame(Routine func, vector<Value> args, bool nested)
        : module(func.unit), pc(func.first), end(func.unit->limits.at(pc)),
          resumeExpression(nested), params(std::move(args)) {}
};

struct Memory {
    const Program *program = nullptr;
    vector<Frame> calls;
    vector<const Unit *> imports;
    unordered_map<string, Value> globals;
    u32 randomState = 0;
    u32 cycles = 0;
    size_t textStorage = 0;
    static constexpr u32 maxCycles = 8000000;
    string reason;
    bool reject(string detail) {
        if (reason.empty()) {
            reason = std::move(detail);
            if (!calls.empty()) {
                const auto &frame = calls.back();
                for (const auto &[name, unit] : program->modules)
                    if (&unit == frame.module) {
                        reason += " (" + name;
                        if (frame.pc < unit.code.size())
                            reason += " +" + to_string(unit.code[frame.pc].at);
                        reason += ")";
                        break;
                    }
            }
        }
        return false;
    }
    bool push(Routine f, vector<Value> args = {}, bool expression = false) {
        if (!f || calls.size() >= 64)
            return reject("函数缺失、重名或嵌套过深");
        calls.emplace_back(f, std::move(args), expression);
        return true;
    }
    bool resolve(Value &v) {
        if (v.variable.empty())
            return true;
        auto &f = calls.back();
        auto &dict = v.variable[0] == '_' ? f.locals : globals;
        if (auto it = dict.find(v.variable); it != dict.end()) {
            v = it->second;
            return true;
        }
        if (v.variable[0] != '@')
            return reject("未赋值的局部变量 " + v.variable);
        if (v.variable.starts_with("@@para") && v.variable.size() == 8 && v.variable[6] >= '0' &&
            v.variable[6] <= '9' && v.variable[7] >= '0' && v.variable[7] <= '9') {
            size_t n = (v.variable[6] - '0') * 10 + v.variable[7] - '0';
            v = n < f.params.size() ? f.params[n] : Value{};
        } else
            v = Value{};
        return true;
    }
    bool operand(const Token &token, string &s) {
        if (!token.indirect) {
            s = token.text;
            return true;
        }
        Value v;
        v.variable = token.text;
        if (!resolve(v))
            return false;
        s = v.isString ? v.text : (v.number ? v.str() : string{});
        return true;
    }
    bool set(const string &name, const Value &val) {
        if (name.empty() || val.text.size() > 16384 || !val.variable.empty())
            return false;
        auto &table = name[0] == '_' ? calls.back().locals : globals;
        if (table.size() >= 32768 && !table.contains(name))
            return false;
        auto &dest = table[name];
        textStorage -= dest.text.size();
        if ((textStorage += val.text.size()) > 16u << 20)
            return false;
        dest = val;
        return true;
    }
    void pop() {
        for (auto &v : calls.back().locals)
            textStorage -= v.second.text.size();
        calls.pop_back();
    }
    bool compute(u32 op, Value a, Value b, Value &v) {
        if (op == 0x210) {
            if (!resolve(b) || !set(a.variable, b))
                return false;
            v = std::move(b);
            return true;
        }
        const string name = a.variable;
        if (!resolve(a) || !resolve(b))
            return false;
        int64_t x = a.number, y = b.number;
        switch (op) {
        case 0x1c9:
        case 0x1ca: {
            bool equal = a.isString == b.isString ? (a.isString ? a.text == b.text : x == y)
                                                  : (!a.test() && !b.test());
            v = int(equal == (op == 0x1c9));
            return true;
        }
        case 0x1cd:
            v = int(a.test() && b.test());
            return true;
        case 0x1ce:
            v = int(a.test() || b.test());
            return true;
        }
        if (a.isString || b.isString)
            return reject("整数运算需要数字");
        int64_t result = 0;
        switch (op) {
        case 0x1c0:
            result = x * y;
            break;
        case 0x1c1:
            if (!y)
                return reject("除数为零");
            result = x / y;
            break;
        case 0x1c2:
            if (!y)
                return reject("模数为零");
            result = x % y;
            break;
        case 0x1c3:
        case 0x211:
            result = x + y;
            break;
        case 0x1c4:
        case 0x212:
            result = x - y;
            break;
        case 0x1c7:
            result = x < y;
            break;
        case 0x1c8:
            result = x <= y;
            break;
        case 0x1cb:
            result = x >= y;
            break;
        case 0x1cc:
            result = x > y;
            break;
        case 0x240:
            result = x + 1;
            break;
        case 0x241:
            result = x - 1;
            break;
        default:
            return false;
        }
        v = int32_t(u32(result));
        return op < 0x210 || set(name, v);
    }
    // The stack belongs to a function frame. When a selector yields, both
    // the stack and the next postfix instruction stay in the caller.
    template <class Builtin>
    bool evaluate(const Token &expr, Value &result, Builtin builtin, bool suspend = false) {
        if (expr.op != 0x101 || calls.empty())
            return false;
        auto &frame = calls.back();
        size_t local = 0;
        vector<Value> temp;
        auto &cursor = suspend ? frame.cursor : local;
        auto &stack = suspend ? frame.stack : temp;
        while (cursor < expr.args.size()) {
            auto &t = expr.args[cursor++];
            if (++cycles > maxCycles || stack.size() > 1024)
                return false;
            if (t.op == 0x110)
                stack.emplace_back(t.number);
            else if (t.op == 0x120)
                stack.emplace_back().variable = t.text;
            else if (t.op == 0x130 || t.op >= 0x1000) {
                if (t.arity > stack.size())
                    return false;
                vector<Value> args;
                for (size_t n = stack.size() - t.arity; n < stack.size(); ++n) {
                    if (!resolve(stack[n]))
                        return false;
                    args.push_back(std::move(stack[n]));
                }
                stack.resize(stack.size() - t.arity);
                if (t.op == 0x130) {
                    if (!suspend)
                        return reject("当前参数不能暂停");
                    auto dest = program->function(*frame.module, imports, t.text);
                    if (!dest)
                        return reject("无法确定函数 " + t.text);
                    return push(dest, std::move(args), true);
                }
                Value answer;
                if (!builtin(t, args, answer))
                    return false;
                stack.push_back(std::move(answer));
            } else {
                Value right, answer;
                if (t.op != 0x240 && t.op != 0x241) {
                    if (stack.empty())
                        return false;
                    right = std::move(stack.back());
                    stack.pop_back();
                }
                if (stack.empty() ||
                    !compute(t.op, std::move(stack.back()), std::move(right), answer))
                    return false;
                stack.back() = std::move(answer);
            }
        }
        if (stack.size() != 1 || !resolve(stack.front()))
            return false;
        result = std::move(stack.front());
        stack.clear();
        cursor = 0;
        return true;
    }
};
} // namespace activesoft
