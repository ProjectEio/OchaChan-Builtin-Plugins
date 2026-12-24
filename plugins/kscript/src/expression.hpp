#pragma once
#include "archive.hpp"
namespace kscript {
// KScript locals are dynamically typed. A zero-initialized register and
// the empty string used by a script have the same empty state.
struct Value {
    variant<monostate, int, string> data;
    Value() = default;
    Value(int n) : data(n) {}
    Value(string s) : data(std::move(s)) {}
    bool empty() const { return holds_alternative<monostate>(data); }
    bool stringType() const { return holds_alternative<string>(data); }
    bool number(int &n) const {
        if (empty()) {
            n = 0;
            return true;
        }
        if (auto p = get_if<int>(&data)) {
            n = *p;
            return true;
        }
        return false;
    }
    string str() const {
        if (empty())
            return {};
        if (auto p = get_if<int>(&data))
            return to_string(*p);
        return get<string>(data);
    }
    bool equals(const Value &v) const {
        if (empty() || v.empty()) {
            auto &w = empty() ? v : *this;
            return w.empty() || (w.stringType() ? w.str().empty() : get<int>(w.data) == 0);
        }
        return data == v.data;
    }
    bool combine(unsigned op, const Value &value) {
        if (op == 10 || op == 11) {
            data = int(equals(value) == (op == 10));
            return true;
        }
        if (op == 14 && (stringType() || value.stringType())) {
            auto joined = str() + value.str();
            if (joined.size() > 65535)
                return false;
            data = std::move(joined);
            return true;
        }
        int a = 0, b = 0;
        if (!number(a) || !value.number(b))
            return false;
        switch (op) {
        case 6:
            data = int(a <= b);
            break;
        case 12:
            data = int(a && b);
            break;
        case 13:
            data = int(a || b);
            break;
        case 14:
            data = int32_t(u32(a) + u32(b));
            break;
        case 15:
            data = int32_t(u32(a) - u32(b));
            break;
        default:
            return false;
        }
        return true;
    }
};
using Values = vector<Value>;
struct Registers {
    map<unsigned, Value> globals;
    map<unsigned, Value> locals;
    static unsigned precedence(unsigned op) {
        if (op == 13)
            return 1;
        if (op == 12)
            return 2;
        if (op == 10 || op == 11 || op == 6)
            return 3;
        return 4;
    }
    bool evaluate(const Script &script, const Expr &e, Value &out, auto &invoke,
                  size_t first = 0) const {
        if (first >= e.size() || !((e.size() - first) & 1))
            return false;
        vector<Value> values;
        vector<u32> pending;
        auto reduce = [&]() {
            if (values.size() < 2 || pending.empty())
                return false;
            unsigned op = pending.back();
            pending.pop_back();
            auto last = std::move(values.back());
            values.pop_back();
            return values.back().combine(op, last);
        };
        for (size_t i = first; i < e.size(); ++i) {
            auto &a = e[i];
            if (a.kind == Tag::Operator) {
                while (!pending.empty() && precedence(pending.back()) >= precedence(a.n))
                    if (!reduce())
                        return false;
                pending.push_back(a.n);
                continue;
            }
            Value value;
            switch (a.kind) {
            case Tag::Number:
            case Tag::Address:
                value = int32_t(a.n);
                break;
            case Tag::Text:
                value = script.texts.at(a.n);
                break;
            case Tag::Symbol:
                value = a.symbol;
                break;
            case Tag::Invoke: {
                auto &op = *a.child;
                Values parts(op.args.size());
                for (size_t j = 0; j < parts.size(); ++j)
                    if (!evaluate(script, op.args[j], parts[j], invoke))
                        return false;
                if (op.op == 10 || op.op == 11) {
                    int index = 0;
                    if (parts.size() != 1 || !parts[0].number(index) || index < 0 || index > 65535)
                        return false;
                    auto &scope = op.op == 10 ? globals : locals;
                    auto it = scope.find(unsigned(index));
                    if (it != scope.end())
                        value = it->second;
                } else if (!invoke(op.op, parts, value))
                    return false;
                break;
            }
            default:
                return false;
            }
            values.push_back(std::move(value));
        }
        while (!pending.empty())
            if (!reduce())
                return false;
        if (values.size() != 1)
            return false;
        out = std::move(values.front());
        return true;
    }
};
} // namespace kscript
