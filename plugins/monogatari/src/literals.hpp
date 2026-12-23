#pragma once
#include "json_mini.hpp"

// Monogatari registers ordered label arrays and asset dictionaries in JS.
// Read only the literal arguments of its registration calls. Never evaluate
// the bootstrap, expressions, callbacks or interpolated template literals.
namespace monogatari {
using namespace ocha::playback;
using Value = json_mini::Value;

struct Script {
    string_view src;
    size_t pos = 0;
    unsigned nodes = 0;
    Value labels, characters, messages;
    bool legacy = false;
    map<string, Value> assets, variables;
    struct Update {
        string destination, source;
        double delta = 0;
    };
    vector<Update> updates;

    static void flatten(map<string, Value> &out, const string &prefix, const Value &node) {
        if (node.type != Value::Object) {
            out[prefix] = node;
            return;
        }
        for (auto &[name, child] : node.obj) {
            if (!name.empty() && name.size() < 256)
                flatten(out, prefix.empty() ? name : prefix + "." + name, child);
        }
    }
    bool token(char c) { return space() && take(c); }
    bool storageCall() {
        return space() && word() == "monogatari" && token('.') && space() && word() == "storage" &&
               token('(') && space();
    }
    bool binding(map<string, string> &vars, const string &prefix, unsigned depth) {
        if (depth > 12 || !token('{'))
            return false;
        for (;;) {
            if (!space())
                return false;
            if (take('}'))
                return true;
            auto key = word();
            if (key.empty() || key.size() > 128 || vars.size() > 128)
                return false;
            if (token(':')) {
                if (!binding(vars, prefix + key + ".", depth + 1))
                    return false;
            } else if (!vars.emplace(key, prefix + key).second)
                return false;
            if (!token(','))
                return token('}');
        }
    }
    bool assignment(const map<string, string> &vars, Update &op, unsigned depth) {
        if (depth > 12 || !token('{') || !space())
            return false;
        string key = word();
        if (key.empty() || key.size() > 128 || !token(':') || !space())
            return false;
        if (depth)
            op.destination += '.';
        op.destination += key;
        if (current() == '{') {
            if (!assignment(vars, op, depth + 1))
                return false;
        } else {
            auto source = vars.find(word());
            if (source == vars.end() || !space())
                return false;
            op.source = source->second;
            if (current() == '+' || current() == '-') {
                const int sign = src[pos++] == '+' ? 1 : -1;
                Value amount;
                if (!space() || current() < '0' || current() > '9' || !literal(amount, 30) ||
                    amount.type != Value::Number)
                    return false;
                op.delta = sign * amount.n;
            }
        }
        token(',');
        return token('}');
    }
    // A data-only subset of Function.Apply. Accept a destructuring read,
    // one arithmetic assignment and no other expressions or side effects.
    bool update(Value &node) {
        map<string, string> vars;
        Update op;
        string group;
        if (!token('(') || !token(')') || !token('=') || !take('>') || !token('{') || !space() ||
            word() != "const" || !binding(vars, "", 0) || !token('=') || !storageCall() ||
            !quoted(group) || !token(')'))
            return false;
        token(';');
        if (!storageCall() || !assignment(vars, op, 0) || !token(')'))
            return false;
        token(';');
        if (!token('}'))
            return false;
        op.source = group + "." + op.source;
        node.type = Value::Number;
        node.n = double(updates.size());
        updates.push_back(std::move(op));
        return true;
    }

    char current() const { return pos < src.size() ? src[pos] : '\0'; }
    bool take(char c) {
        if (current() != c)
            return false;
        ++pos;
        return true;
    }
    bool space() {
        for (;;) {
            while (current() && strchr(" \t\r\n", current()))
                ++pos;
            if (src.substr(pos, 2) == "//") {
                pos = min(src.size(), src.find('\n', pos));
            } else if (src.substr(pos, 2) == "/*") {
                auto end = src.find("*/", pos + 2);
                if (end == src.npos)
                    return false;
                pos = end + 2;
            } else
                return true;
        }
    }
    static bool identifier(char c) {
        return isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '$';
    }
    string word() {
        size_t begin = pos;
        while (identifier(current()))
            ++pos;
        return string(src.substr(begin, pos - begin));
    }
    bool quoted(string &out, bool strict = true) {
        char q = current();
        if (q != '\'' && q != '"' && q != '`')
            return false;
        ++pos;
        while (current()) {
            char c = src[pos++];
            if (c == q)
                return true;
            if (q == '`' && strict && c == '$' && current() == '{')
                return false;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (!current())
                return false;
            c = src[pos++];
            if (c == 'u') {
                json_mini::Parser unicode{src.data() + pos, src.data() + src.size()};
                uint32_t cp;
                if (!unicode.parseHex4(cp))
                    return false;
                pos += 4;
                if (cp >= 0xd800 && cp < 0xdc00) {
                    if (!take('\\') || !take('u'))
                        return false;
                    unicode.p = src.data() + pos;
                    uint32_t lo;
                    if (!unicode.parseHex4(lo) || lo < 0xdc00 || lo > 0xdfff)
                        return false;
                    pos += 4;
                    cp = 0x10000 + (cp - 0xd800) * 1024 + lo - 0xdc00;
                } else if (cp >= 0xdc00 && cp <= 0xdfff)
                    return false;
                json_mini::Parser::appendUtf8(out, cp);
            } else if (c != '\n')
                out += c == 'n' ? '\n' : c == 'r' ? '\r' : c == 't' ? '\t' : c;
        }
        return false;
    }
    bool literal(Value &v, int depth = 0) {
        if (!space() || depth > 32 || ++nodes > 160000)
            return false;
        if (current() == '[' || current() == '{') {
            const bool list = src[pos++] == '[';
            const char close = list ? ']' : '}';
            v.type = list ? Value::Array : Value::Object;
            while (space()) {
                if (take(close))
                    return true;
                if (list) {
                    if (!literal(v.arr.emplace_back(), depth + 1))
                        return false;
                } else {
                    string key;
                    if (identifier(current()))
                        key = word();
                    else if (!quoted(key))
                        return false;
                    if (!space() || !take(':'))
                        return false;
                    if (!space())
                        return false;
                    bool action = key == "Apply" && current() == '(';
                    auto &item = v.obj.emplace_back(std::move(key), Value{}).second;
                    if (!(action ? update(item) : literal(item, depth + 1)))
                        return false;
                }
                if (!space())
                    return false;
                if (!take(','))
                    return take(close);
            }
            return false;
        }
        if (identifier(current()) || current() == '-') {
            const size_t begin = pos;
            while (identifier(current()) || current() == '-' || current() == '.')
                ++pos;
            return json_mini::parse(string(src.substr(begin, pos - begin)), v);
        }
        v.type = Value::String;
        return quoted(v.s);
    }

    bool load(string_view content, bool defaults = false) {
        src = content;
        pos = 0;
        while (space() && current()) {
            if (current() == '\'' || current() == '"' || current() == '`') {
                string skip;
                if (!quoted(skip, false))
                    return false;
                continue;
            }
            if (!identifier(current())) {
                ++pos;
                continue;
            }
            const auto name = word();
            if (!defaults && (name == "var" || name == "let" || name == "const")) {
                if (!space()) return false;
                auto group = word();
                if (!token('=') || !space() || current() != '{') continue;
                Value *target = nullptr;
                if (group == "script") {
                    legacy = true;
                    target = &labels;
                } else if (group == "characters") target = &characters;
                else if (group == "messages") target = &messages;
                else if (group == "music" || group == "voice" || group == "sound" ||
                         group == "scenes" || group == "images") {
                    if (group == "voice" || group == "sound") group += "s";
                    target = &assets[group];
                }
                if (!target) continue;
                Value data;
                if (!literal(data) || data.type != Value::Object || !space() ||
                    (current() && current() != ';' && current() != ',' &&
                     !src.substr(pos).starts_with("var ") && !src.substr(pos).starts_with("let ") &&
                     !src.substr(pos).starts_with("const ")))
                    return false;
                *target = std::move(data);
                continue;
            }
            if (name != "monogatari" || !space() || !take('.') || !space())
                continue;
            string method = word();
            if (method == "storage" && defaults) {
                Value data;
                if (!token('(') || !literal(data) || data.type != Value::Object || !token(')'))
                    return false;
                flatten(variables, "", data);
                continue;
            }
            if (method == "action") {
                string action;
                if (!space() || !take('(') || !space() || !quoted(action) || action != "message" ||
                    !space() || !take(')') || !space() || !take('.') || !space())
                    continue;
                method = word();
                if (method != "messages")
                    continue;
            } else if (method != "script" && method != "characters" && method != "assets")
                continue;
            if (!space() || !take('(') || !space())
                return false;
            string group;
            if (method == "assets" && (!quoted(group) || !space() || !take(',')))
                return false;
            Value data;
            if (!literal(data) || data.type != Value::Object || !space())
                return false;
            if (take(',') && !space())
                return false;
            if (!take(')'))
                return false;
            auto &target = method == "script"       ? labels
                           : method == "characters" ? characters
                           : method == "messages"   ? messages
                                                    : assets[group];
            target.type = Value::Object;
            for (auto &field : data.obj)
                target.obj.push_back(std::move(field));
        }
        src = {};
        if (defaults)
            return true;
        if (!labels.get("Start")) {
            for (auto &[language, container] : labels.obj) {
                if (container.get("Start")) {
                    Value localized = std::move(container);
                    labels = std::move(localized);
                    break;
                }
            }
        }
        auto first = labels.get("Start");
        return first && !first->arr.empty();
    }
};
} // namespace monogatari
