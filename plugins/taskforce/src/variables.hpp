#pragma once
#include "script.hpp"
#include <cmath>

namespace taskforce {
using Names = map<string, double>;
// Taskforce expressions have numeric variables, array subscripts and BASIC
// comparisons. Parse only this grammar; never evaluate host language code.
struct Expression {
    const Names &values;
    string_view s;
    unsigned budget = 256;
    bool valid = true;
    void ws() { s = trim(s); }
    bool take(string_view token) {
        ws();
        if (!s.starts_with(token))
            return false;
        if (identifierChar(token.front()) && s.size() > token.size() &&
            identifierChar(s[token.size()]))
            return false;
        s.remove_prefix(token.size());
        return true;
    }
    double checked(double v) {
        if (!isfinite(v) || v < INT32_MIN || v > INT32_MAX)
            valid = false;
        return valid ? v : 0;
    }
    string variable(unsigned depth) {
        ws();
        if (s.empty() || (s.front() >= '0' && s.front() <= '9'))
            return {};
        size_t n = 0;
        while (n < s.size() && identifierChar(s[n]))
            ++n;
        if (!n || n > 128)
            return {};
        string key(s.substr(0, n));
        s.remove_prefix(n);
        if (take("(")) {
            double sub = eval(1, depth + 1);
            if (!valid || sub < 0 || sub > 65535 || trunc(sub) != sub || !take(")"))
                return {};
            key += "(" + to_string(int(sub)) + ")";
        }
        return key;
    }
    double atom(unsigned depth) {
        ws();
        if (!valid || depth > 32 || !budget || s.empty()) {
            valid = false;
            return 0;
        }
        --budget;
        if (take("-"))
            return checked(-atom(depth + 1));
        if (take("+"))
            return atom(depth + 1);
        if (take("(")) {
            auto v = eval(1, depth + 1);
            if (!take(")"))
                valid = false;
            return v;
        }
        if (s.front() >= '0' && s.front() <= '9') {
            double v = 0;
            while (!s.empty() && s.front() >= '0' && s.front() <= '9') {
                v = checked(v * 10 + (s.front() - '0'));
                s.remove_prefix(1);
            }
            if (s.starts_with('.')) {
                s.remove_prefix(1);
                unsigned digits = 0;
                double scale = .1;
                while (!s.empty() && s.front() >= '0' && s.front() <= '9') {
                    v += scale * (s.front() - '0');
                    s.remove_prefix(1);
                    ++digits;
                    scale *= .1;
                }
                if (!digits || digits > 9)
                    valid = false;
            }
            return checked(v);
        }
        string key = variable(depth);
        if (key.empty())
            valid = false;
        auto it = values.find(key);
        return it == values.end() ? 0 : it->second;
    }
    double eval(int priority, unsigned depth) {
        double lhs = atom(depth);
        struct Op {
            string_view name;
            int rank;
        };
        constexpr Op ops[] = {{"or", 1}, {"and", 2}, {"<>", 3}, {"<=", 3}, {">=", 3},
                              {"=", 3},  {"<", 3},   {">", 3},  {"+", 4},  {"-", 4},
                              {"*", 5},  {"/", 5},   {"%", 5}};
        while (valid) {
            string_view op;
            for (auto &test : ops)
                if (test.rank >= priority && take(test.name)) {
                    op = test.name;
                    double rhs = eval(test.rank + 1, depth + 1);
                    if (!valid)
                        return 0;
                    if (op == "or")
                        lhs = lhs != 0 || rhs != 0;
                    else if (op == "and")
                        lhs = lhs != 0 && rhs != 0;
                    else if (op == "<>")
                        lhs = lhs != rhs;
                    else if (op == "<=")
                        lhs = lhs <= rhs;
                    else if (op == ">=")
                        lhs = lhs >= rhs;
                    else if (op == "=")
                        lhs = lhs == rhs;
                    else if (op == "<")
                        lhs = lhs < rhs;
                    else if (op == ">")
                        lhs = lhs > rhs;
                    else if (op == "+")
                        lhs += rhs;
                    else if (op == "-")
                        lhs -= rhs;
                    else if (op == "*")
                        lhs *= rhs;
                    else if (rhs == 0)
                        valid = false;
                    else if (op == "/")
                        lhs /= rhs;
                    else
                        lhs = fmod(lhs, rhs);
                    lhs = checked(lhs);
                    break;
                }
            if (op.empty())
                break;
        }
        return lhs;
    }
};
struct Variables {
    Names values;
    bool assign(const string &key, double v) {
        if (key.empty() || !isfinite(v) || v < INT32_MIN || v > INT32_MAX ||
            (values.size() >= 8192 && !values.contains(key)))
            return false;
        values[key] = v;
        return true;
    }
    bool address(string_view value, string &key) const {
        if (value.size() > 1024)
            return false;
        auto text = lower(string(value));
        Expression exp{values, text};
        key = exp.variable(0);
        return exp.valid && !key.empty() && trim(exp.s).empty();
    }
    bool compute(string_view value, double &result) const {
        if (value.size() > 1024)
            return false;
        auto text = lower(string(value));
        Expression exp{values, text};
        result = exp.eval(1, 0);
        return exp.valid && trim(exp.s).empty();
    }
    bool integer(string_view src, int &out, int lo = -1000000000, int hi = 1000000000) const {
        double v;
        if (!compute(src, v) || v < lo || v > hi)
            return false;
        out = int(v);
        return true;
    }
    bool assignment(string_view value) {
        auto eq = value.find('=');
        string key;
        double v;
        return eq != value.npos && address(value.substr(0, eq), key) &&
               compute(value.substr(eq + 1), v) && assign(key, v);
    }
    bool numbers(const vector<string> &args, size_t index, auto &...targets) const {
        return args.size() >= index + sizeof...(targets) &&
               (integer(args[index++], targets) && ...);
    }
};
} // namespace taskforce
