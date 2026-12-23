#pragma once
#include "runtime/resources.hpp"
#include <charconv>
#include <cmath>
#include <cstdlib>

namespace cryengine {
using namespace ocha::playback;
// Bounded reader for the attribute-only, UTF-8 mission export.
struct Tag {
    string name;
    map<string, string> attr;
    vector<Tag> children;
    string value(const string &key, const string &def = {}) const {
        auto it = attr.find(key);
        return it == attr.end() ? def : it->second;
    }
    bool flag(const string &key, bool initial, bool &out) const {
        auto v = value(key, initial ? "1" : "0");
        out = v == "1";
        return out || v == "0";
    }
    bool number(const string &key, float initial, float limit, float &out) const {
        if (!attr.contains(key)) {
            out = initial;
            return true;
        }
        auto v = value(key);
        char *end = nullptr;
        out = strtof(v.c_str(), &end);
        return !v.empty() && end == v.data() + v.size() && out >= 0 && out <= limit;
    }
    bool id(const string &key, int &out) const {
        auto v = value(key);
        auto r = from_chars(v.data(), v.data() + v.size(), out);
        return r.ec == errc{} && r.ptr == v.data() + v.size() && out >= 0;
    }
};
struct Xml {
    string_view input;
    unsigned count = 0;
    bool eat(string_view word) {
        if (!input.starts_with(word))
            return false;
        input.remove_prefix(word.size());
        return true;
    }
    void trim() {
        while (!input.empty() && string_view(" \t\r\n").find(input.front()) != string_view::npos)
            input.remove_prefix(1);
    }
    bool name(string &out) {
        auto n = input.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_:.-");
        if (!n || n > 128)
            return false;
        out = input.substr(0, n);
        input.remove_prefix(n);
        return true;
    }
    bool attribute(string &s) {
        if (!eat("\""))
            return false;
        while (!eat("\"")) {
            if (input.empty() || input.front() == '<' || s.size() >= 1024)
                return false;
            if (eat("&amp;"))
                s += '&';
            else if (eat("&lt;"))
                s += '<';
            else if (eat("&gt;"))
                s += '>';
            else if (eat("&quot;"))
                s += '"';
            else if (eat("&apos;"))
                s += '\'';
            else if (eat("&#10;"))
                s += '\n';
            else {
                if (input.front() == '&')
                    return false;
                s += input.front();
                input.remove_prefix(1);
            }
        }
        return true;
    }
    bool element(Tag &tag, unsigned depth = 0) {
        if (depth > 12 || ++count > 1500 || !eat("<") || !name(tag.name))
            return false;
        trim();
        while (!eat(">")) {
            if (eat("/>"))
                return true;
            string key, v;
            if (tag.attr.size() >= 64 || !name(key))
                return false;
            trim();
            if (!eat("="))
                return false;
            trim();
            if (!attribute(v) || !tag.attr.emplace(key, v).second)
                return false;
            trim();
        }
        for (;;) {
            trim();
            if (eat("</")) {
                if (!eat(tag.name))
                    return false;
                trim();
                return eat(">");
            }
            if (eat("<!--")) {
                auto e = input.find("-->");
                if (e == input.npos)
                    return false;
                input.remove_prefix(e + 3);
                continue;
            }
            if (!element(tag.children.emplace_back(), depth + 1))
                return false;
        }
    }
    bool document(Tag &mission) {
        if (input.find('\0') != input.npos)
            return false;
        eat("\xef\xbb\xbf");
        trim();
        if (eat("<?xml ")) {
            auto end = input.find("?>");
            if (end == input.npos)
                return false;
            input.remove_prefix(end + 2);
            trim();
        }
        if (!element(mission))
            return false;
        trim();
        return input.empty();
    }
};
} // namespace cryengine
