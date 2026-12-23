#pragma once
#include "data.hpp"
namespace taskforce {
// Taskforce uses an XML fragment containing several top-level elements.
// Accept only quoted attributes and local text. There is no external resolver.
struct Config {
    struct Style {
        int x = 0, y = 0, size = 24, alpha = 255, width = 0, height = 0, offsetX = 0, offsetY = 0,
            spacing = 0;
        u32 color = 0xffffffff, shadow = 0xff000000;
        string image;
    };
    string title, folder, prompt;
    int width = 0, height = 0;
    Style box, text, name, select;
    using Attrs = map<string, string>;
    static bool attrInt(const Attrs &a, const string &key, int &v, int lo = -8192, int hi = 8192) {
        auto it = a.find(key);
        return it == a.end() || (number(it->second, v) && v >= lo && v <= hi);
    }
    static bool color(const Attrs &a, const string &key, u32 &v) {
        auto it = a.find(key);
        if (it == a.end())
            return true;
        auto &s = it->second;
        if (s.size() != 7 || s[0] != '#')
            return false;
        auto end = s.data() + s.size();
        auto r = from_chars(s.data() + 1, end, v, 16);
        v |= 0xff000000;
        return r.ec == errc{} && r.ptr == end;
    }
    static bool style(const Attrs &a, Style &s) {
        if (auto it = a.find("file"); it != a.end()) {
            s.image = pathKey(it->second);
            if (s.image.empty())
                return false;
        }
        return attrInt(a, "x", s.x) && attrInt(a, "y", s.y) && attrInt(a, "size", s.size, 1, 256) &&
               attrInt(a, "alpha", s.alpha, 0, 255) && attrInt(a, "width", s.width, 1) &&
               attrInt(a, "height", s.height, 1) && attrInt(a, "textoffsetx", s.offsetX) &&
               attrInt(a, "textoffsety", s.offsetY) && attrInt(a, "hmargin", s.spacing) &&
               color(a, "color", s.color) && color(a, "shadow", s.shadow);
    }
    bool attributes(const string &path, const Attrs &a) {
        if (path == "/advsystem/screen") {
            if (width || height || !attrInt(a, "width", width, 1) ||
                !attrInt(a, "height", height, 1))
                return false;
            return width && height && u64(width) * height <= 16777216;
        }
        if (path == "/advsystem/text/window")
            return style(a, box);
        if (path == "/advsystem/text/normalmode/text" || path == "/advsystem/text/normalmode/font")
            return style(a, text);
        if (path == "/advsystem/text/normalmode/name")
            return style(a, name);
        if (path == "/advsystem/text/normalmode/select")
            return style(a, select);
        return true;
    }
    static string expandText(string_view raw) {
        string out;
        while (!raw.empty()) {
            if (raw.starts_with("&amp;")) {
                out += '&';
                raw.remove_prefix(5);
            } else if (raw.starts_with("&quot;")) {
                out += '"';
                raw.remove_prefix(6);
            } else if (raw.starts_with("&apos;")) {
                out += '\'';
                raw.remove_prefix(6);
            } else if (raw.starts_with("&lt;")) {
                out += '<';
                raw.remove_prefix(4);
            } else if (raw.starts_with("&gt;")) {
                out += '>';
                raw.remove_prefix(4);
            } else {
                out += raw.front();
                raw.remove_prefix(1);
            }
        }
        return out;
    }
    bool parse(string_view raw) {
        if (raw.empty() || raw.size() > 262144)
            return false;
        auto decoded = utf8(raw);
        if (!validText(decoded))
            return false;
        string_view s = decoded;
        string path;
        while (!(s = trim(s)).empty()) {
            if (s.starts_with("<!--") || s.starts_with("<?")) {
                string_view tail = s.starts_with("<!--") ? "-->" : "?>";
                auto end = s.find(tail);
                if (end == string::npos)
                    return false;
                s.remove_prefix(end + tail.size());
                continue;
            }
            if (!s.starts_with('<')) {
                auto end = s.find('<');
                if (end == string::npos || path.empty())
                    return false;
                string content = expandText(trim(s.substr(0, end)));
                if (path == "/title")
                    title = content;
                if (path == "/datafolder") {
                    if (!folder.empty())
                        return false;
                    folder = pathKey(content);
                    if (folder.empty() || folder.find('/') != string::npos)
                        return false;
                }
                if (path == "/advsystem/text/nextprompt") {
                    prompt = pathKey(content);
                    if (prompt.empty())
                        return false;
                }
                s.remove_prefix(end);
                continue;
            }
            auto end = s.find('>');
            if (end == string::npos || end > 8192)
                return false;
            auto tag = trim(s.substr(1, end - 1));
            s.remove_prefix(end + 1);
            if (tag.empty() || tag.starts_with('!'))
                return false;
            if (tag.starts_with('/')) {
                auto prev = path.rfind('/');
                if (prev == string::npos ||
                    lower(string(trim(tag.substr(1)))) != path.substr(prev + 1))
                    return false;
                path.resize(prev);
                continue;
            }
            bool leaf = tag.ends_with('/');
            if (leaf)
                tag = trim(tag.substr(0, tag.size() - 1));
            auto type = tag.substr(0, tag.find_first_of(" \t\r\n"));
            if (type.empty() || type.find('/') != string::npos || type.size() > 96 ||
                path.size() > 1024)
                return false;
            string next = path + "/" + lower(string(type));
            tag.remove_prefix(type.size());
            Attrs attrs;
            while (!(tag = trim(tag)).empty()) {
                auto eq = tag.find('=');
                if (!eq || eq == string::npos || attrs.size() >= 64)
                    return false;
                string key = lower(string(trim(tag.substr(0, eq))));
                tag = trim(tag.substr(eq + 1));
                if (tag.empty() || (tag.front() != '"' && tag.front() != '\''))
                    return false;
                auto quote = tag.find(tag.front(), 1);
                if (quote == string::npos ||
                    !attrs.emplace(key, expandText(tag.substr(1, quote - 1))).second)
                    return false;
                tag.remove_prefix(quote + 1);
            }
            if (!attributes(next, attrs))
                return false;
            if (!leaf)
                path = std::move(next);
        }
        return path.empty() && !folder.empty() && width > 0 && height > 0;
    }
};
} // namespace taskforce
