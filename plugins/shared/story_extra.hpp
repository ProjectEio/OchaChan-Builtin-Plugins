#pragma once
#include "runtime/resources.hpp"
#include <cctype>
#include <cmath>

namespace ocha::playback::story_extra {
using Variables = map<string, string>;

// Parse only side-effect-free script expressions. No callbacks, object access or host eval.
struct Expression {
    const Variables &vars;
    string_view src;
    size_t pos = 0;
    int budget = 1024;
    bool valid = true;
    void space() {
        while (pos < src.size() && isspace(u8(src[pos]))) ++pos;
    }
    static bool nameChar(char c) {
        return isalnum(u8(c)) || u8(c) >= 128 || c == '_' || c == '.' || c == '$';
    }
    bool take(string_view s) {
        space();
        if (!src.substr(pos).starts_with(s)) return false;
        if (isalpha(u8(s.front())) && pos + s.size() < src.size() && nameChar(src[pos + s.size()]))
            return false;
        pos += s.size();
        return true;
    }
    static bool numeric(const string &s, double &n) {
        if (s.empty()) return false;
        char *end = nullptr;
        n = strtod(s.c_str(), &end);
        return end == s.c_str() + s.size() && isfinite(n);
    }
    static bool truth(const string &s) {
        double n;
        return numeric(s, n) ? n != 0 : !s.empty() && lower(s) != "false";
    }
    string value(double n) {
        if (!isfinite(n)) return error();
        if (fabs(n) < 1e16 && trunc(n) == n) return to_string(static_cast<long long>(n));
        char buf[48];
        snprintf(buf, sizeof(buf), "%.15g", n);
        return buf;
    }
    string error() {
        valid = false;
        return {};
    }
    string atom(int depth, bool active) {
        space();
        if (pos == src.size()) return error();
        if (take("(")) {
            auto s = parse(1, depth + 1, active);
            return take(")") ? s : error();
        }
        if (take("not")) return truth(parse(3, depth + 1, active)) ? "0" : "1";
        if (take("!")) return truth(parse(6, depth + 1, active)) ? "0" : "1";
        if (src[pos] == '-' || src[pos] == '+') {
            char sign = src[pos++];
            auto s = parse(6, depth + 1, active);
            if (!active) return {};
            double n;
            return numeric(s, n) ? value(sign == '-' ? -n : n) : error();
        }
        if (src[pos] == '\'' || src[pos] == '"') {
            char q = src[pos++];
            string s;
            while (pos < src.size()) {
                char c = src[pos++];
                if (c == q) return s;
                if (c == '\\' && pos < src.size()) {
                    char next = src[pos++];
                    if (next == 'n') c = '\n';
                    else if (next == 't') c = '\t';
                    else if (next == q || next == '\\') c = next;
                    else { s += c; c = next; }
                }
                s += c;
            }
            return error();
        }
        const size_t start = pos;
        if (src[pos] == '%') ++pos;
        const size_t name = pos;
        while (pos < src.size() && nameChar(src[pos])) ++pos;
        if (pos == name) return error();
        if (!active) return {};
        auto key = lower(string(src.substr(start, pos - start)));
        if (key == "true") return "1";
        if (key == "false") return "0";
        if (auto it = vars.find(key); it != vars.end()) return it->second;
        if (key[0] == '%') return "0";
        double n;
        if (numeric(key, n)) return key;
        return {};
    }
    string calc(const string &a, string_view op, const string &b) {
        if (op == "or" || op[0] == '|') return truth(a) || truth(b) ? "1" : "0";
        if (op == "and" || op[0] == '&') return truth(a) && truth(b) ? "1" : "0";
        double x, y;
        bool numbers = numeric(a, x) && numeric(b, y);
        int cmp = numbers ? (x < y ? -1 : x > y ? 1 : 0) : a.compare(b);
        if (op == "==" || op == "===" || op == "=") return !cmp ? "1" : "0";
        if (op == "!=" || op == "!==" || op == "<>") return cmp ? "1" : "0";
        if (op == "<") return cmp < 0 ? "1" : "0";
        if (op == ">") return cmp > 0 ? "1" : "0";
        if (op == "<=") return cmp <= 0 ? "1" : "0";
        if (op == ">=") return cmp >= 0 ? "1" : "0";
        if (!numbers) return op == "+" && a.size() + b.size() <= 65536 ? a + b : error();
        if (op == "+") return value(x + y);
        if (op == "-") return value(x - y);
        if (op == "*") return value(x * y);
        if (y == 0) return error();
        return value(op == "/" ? x / y : fmod(x, y));
    }
    string parse(int priority = 1, int depth = 0, bool active = true) {
        if (depth > 48 || --budget < 0) return error();
        string left = atom(depth, active);
        while (valid) {
            space();
            const size_t start = pos;
            int prec;
            if (take("||") || take("|") || take("or")) prec = 1;
            else if (take("&&") || take("&") || take("and")) prec = 2;
            else if (take("===") || take("!==") || take("==") || take("!=") || take("<>") ||
                     take(">=") || take("<=") || take("<") || take(">") || take("=")) prec = 3;
            else if (take("+") || take("-")) prec = 4;
            else if (take("*") || take("/") || take("%") || take("mod")) prec = 5;
            else break;
            if (prec < priority) {
                pos = start;
                break;
            }
            string_view op = src.substr(start, pos - start);
            bool skip = (prec == 1 && truth(left)) || (prec == 2 && !truth(left));
            string right = parse(prec + 1, depth + 1, active && !skip);
            if (valid && active) left = calc(left, op, right);
        }
        return left;
    }
    bool read(string &out) {
        if (src.size() > 65536) return false;
        auto result = parse();
        if (!valid || pos != src.size() || result.size() > 65536) return false;
        out = std::move(result);
        return true;
    }
};

inline bool evalCondition(const Variables &vars, string_view expr) {
    string s;
    return Expression{vars, expr}.read(s) && Expression::truth(s);
}
inline bool assignVar(Variables &vars, string_view stmt) {
    Expression reader{vars, stmt};
    reader.space();
    size_t start = reader.pos;
    if (stmt.substr(start).starts_with('%')) ++reader.pos;
    size_t name = reader.pos;
    while (reader.pos < stmt.size() && Expression::nameChar(stmt[reader.pos])) ++reader.pos;
    if (reader.pos == name || reader.pos - start > 256) return false;
    auto key = lower(string(stmt.substr(start, reader.pos - start)));
    reader.space();
    size_t pos = reader.pos;
    bool increment = reader.take("++") || reader.take("--");
    bool compound = increment || reader.take("+=") || reader.take("-=") || reader.take("*=") ||
                    reader.take("/=") || reader.take("%=");
    if (!compound && !reader.take("=")) return false;
    string val = "1";
    if (!increment) val = reader.parse();
    if (compound) {
        auto it = vars.find(key);
        val = reader.calc(it == vars.end() ? "0" : it->second, stmt.substr(pos, 1), val);
    }
    reader.take(";");
    reader.space();
    if (!reader.valid || reader.pos != stmt.size() || val.size() > 65536 ||
        (vars.size() >= 1024 && !vars.count(key))) return false;
    vars[key] = std::move(val);
    return true;
}

// Expand only existing variables. Unknown markup stays intact and values are never reparsed.
inline string expand(const Variables &vars, string_view text, char open, char close) {
    string result;
    size_t start = 0;
    while (start < text.size()) {
        size_t at = text.find(open, start);
        result += text.substr(start, at - start);
        if (at == text.npos) break;
        if (close && at + 1 < text.size() && text[at + 1] == open) {
            result += open;
            start = at + 2;
            continue;
        }
        size_t end = at + 1;
        while (end < text.size() && Expression::nameChar(text[end])) ++end;
        if (end == at + 1 || (close && (end == text.size() || text[end] != close))) {
            result += open;
            start = at + 1;
            continue;
        }
        auto key = text.substr(at + !!close, end - at - !!close);
        start = end + !!close;
        auto it = vars.find(lower(string(key)));
        if (it == vars.end()) result += text.substr(at, start - at);
        else result += it->second;
        if (result.size() > 65536) return {};
    }
    return result;
}
} // namespace ocha::playback::story_extra
