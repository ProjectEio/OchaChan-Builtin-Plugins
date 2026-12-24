#pragma once
#include "story.hpp"
#include <charconv>
#include <cctype>
namespace gem {
inline size_t rune(string_view s) {
    if (s.empty())
        return 0;
    u8 c = s[0];
    if (c < 128)
        return 1;
    size_t n = c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
    if (s.size() < n)
        return 0;
    for (size_t i = 1; i < n; ++i)
        if ((u8(s[i]) & 192) != 128)
            return 0;
    return n;
}
struct Ruby {
    size_t offset = 0;
    int fraction = 0;
    string glyph;
};
struct Text {
    string plain;
    vector<pair<double, size_t>> visible;
    vector<Ruby> ruby;
    vector<size_t> breaks;
    double end = 0;
    int speed = 100;
    bool append(string_view rest, double start, int duration, int ratio) {
        double time = max(start, end);
        if (ratio > 0)
            speed = ratio;
        size_t base = visible.size();
        while (!rest.empty()) {
            if (plain.size() > 32768)
                return false;
            if (rest.front() == '\\') {
                if (rest.size() < 2)
                    return false;
                char op = rest[1];
                rest.remove_prefix(2);
                if (op == 'n')
                    plain += '\n';
                else if (op == 'w') {
                    time += 100;
                    continue;
                } else if (op == 'k') {
                    breaks.push_back(plain.size());
                    continue;
                } else if (op == '\\')
                    plain += '\\';
                else if (op == 's' || op == 'r') {
                    Ruby r;
                    r.offset = plain.size();
                    if (op == 'r') {
                        size_t n = rune(rest);
                        if (!n)
                            return false;
                        r.glyph = rest.substr(0, n);
                        rest.remove_prefix(n);
                    }
                    int num = 0;
                    auto result = from_chars(rest.data(), rest.data() + rest.size(), num);
                    if (result.ec != errc() || num < 0 || num > (op == 's' ? 2000 : 100))
                        return false;
                    rest.remove_prefix(size_t(result.ptr - rest.data()));
                    if (op == 's')
                        speed = num ? num : 100;
                    else {
                        r.fraction = num;
                        ruby.push_back(std::move(r));
                    }
                    continue;
                } else
                    return false;
            } else {
                auto n = rune(rest);
                if (!n)
                    return false;
                plain += rest.substr(0, n);
                rest.remove_prefix(n);
            }
            visible.emplace_back(time, plain.size());
            time += 2500. / max(1, speed);
        }
        if (duration >= 0 && visible.size() > base && time > visible[base].first) {
            auto from = visible[base].first;
            for (size_t j = base; j < visible.size(); ++j)
                visible[j].first = from + duration * (visible[j].first - from) / (time - from);
            time = from + duration;
        }
        end = time;
        return true;
    }
    size_t at(double elapsed) const {
        auto it = upper_bound(visible.begin(), visible.end(), elapsed,
                              [](double a, const auto &b) { return a < b.first; });
        return it == visible.begin() ? 0 : prev(it)->second;
    }
};
inline string_view trim(string_view s) {
    while (!s.empty() && isspace(u8(s.front())))
        s.remove_prefix(1);
    while (!s.empty() && isspace(u8(s.back())))
        s.remove_suffix(1);
    return s;
}
inline bool quoted(string_view s, string &result) {
    s = trim(s);
    if (s.size() < 2 || s.front() != '"' || s.back() != '"')
        return false;
    s.remove_prefix(1);
    s.remove_suffix(1);
    if (s.empty() || s.find_first_of("\"\r\n") != s.npos || s.size() > 512)
        return false;
    result = string(s);
    return true;
}
struct Flags {
    map<string, bool> scene, engine;
    bool access(string_view token, const map<string, bool> *&group, string &key) const {
        token = trim(token);
        if (token.starts_with("gameScene[")) {
            group = &scene;
            token.remove_prefix(10);
        } else if (token.starts_with("engine[")) {
            group = &engine;
            token.remove_prefix(7);
        } else
            return false;
        if (!token.ends_with("]"))
            return false;
        token.remove_suffix(1);
        return quoted(token, key);
    }
    bool test(string_view condition, bool &value) const {
        condition = trim(condition);
        if (condition.empty()) {
            value = true;
            return true;
        }
        if (!condition.starts_with("return "))
            return false;
        condition = trim(condition.substr(7));
        if (condition.ends_with(";"))
            condition = trim(condition.substr(0, condition.size() - 1));
        bool inv = condition.starts_with("not ");
        if (inv)
            condition = trim(condition.substr(4));
        if (condition == "true" || condition == "false") {
            value = (condition == "true") != inv;
            return true;
        }
        const map<string, bool> *group = nullptr;
        string key;
        if (!access(condition, group, key))
            return false;
        auto it = group->find(key);
        value = (it != group->end() && it->second) != inv;
        return true;
    }
    bool assign(string_view statement) {
        auto i = statement.find('=');
        if (i == statement.npos)
            return false;
        string key;
        const map<string, bool> *group = nullptr;
        if (!access(statement.substr(0, i), group, key))
            return false;
        auto s = trim(statement.substr(i + 1));
        if (s != "true" && s != "false")
            return false;
        auto &flags = group == &scene ? scene : engine;
        if (flags.size() > 1024)
            return false;
        flags[key] = s == "true";
        return true;
    }
};
} // namespace gem
