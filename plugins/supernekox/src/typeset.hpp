#pragma once
#include "gpc.hpp"
namespace supernekox {
// Preserve ruby runs and horizontal spacing in the dialogue string. The same
// representation is retained in the reader's history, including after load.
struct Typeset {
    ocha_session output = nullptr;
    static constexpr char ruby = '\x1c', end = '\x1d', space = '\x1e';
    static bool pointSize(string_view &part, unsigned &value) {
        if (part.size() < 2 || part[0] < '0' || part[0] > '9' || part[1] < '0' || part[1] > '9')
            return false;
        value = unsigned((part[0] - '0') * 10 + part[1] - '0');
        part.remove_prefix(2);
        return value && value <= 48;
    }
    static bool control(string_view &s, string &out) {
        unsigned size = 0;
        if (s.starts_with('B')) {
            s.remove_prefix(1);
            if (!pointSize(s, size))
                return false;
            out += space;
            out += char(size + 32);
            return true;
        }
        if (!s.starts_with("I@"))
            return false;
        s.remove_prefix(2);
        bool colored = s.starts_with("FA@");
        if (colored)
            s.remove_prefix(3);
        if (!s.starts_with('K'))
            return false;
        s.remove_prefix(1);
        if (!pointSize(s, size))
            return false;
        if (colored) {
            if (!s.starts_with("@P1"))
                return false;
            s.remove_prefix(3);
        }
        string_view suffix = colored ? "@P0@F7@J" : "@J";
        auto n = s.find(suffix);
        if (!n || n > 128 || s.substr(0, n).find_first_of("@\r\n") != string_view::npos)
            return false;
        out += ruby;
        out += char(32 + size);
        out.append(s.substr(0, n));
        out += end;
        s.remove_prefix(n + suffix.size());
        return !s.empty() && s.front() != '\n';
    }
    static float advance(string_view part) {
        float n = 0;
        for (unsigned char ch : part) {
            if (ch < 128)
                n += 0.5f;
            else if (ch >= 192)
                n += 1.f;
        }
        return n;
    }
    void drawLine(auto &, const string &line, float x, float y, float w, float h) const {
        if (!output || line.empty())
            return;
        float rows = 1.f + float(count(line.begin(), line.end(), '\n'));
        bool annotated = line.find(ruby) != string::npos;
        float font = min(29.f, h / rows / (annotated ? 1.65f : 1.23f));
        if (!annotated && line.find(space) == string::npos) {
            ocha_draw_text(output, 0, x, y, font, w, 0xfff8f8ff, line.c_str());
            return;
        }
        auto emit = [&](string_view text, float left, float top, float size, float width) {
            if (!text.empty() && width > 0)
                ocha_draw_text(output, 0, left, top, size, width, 0xfff8f8ff, string(text).c_str());
        };
        const float left = x, right = x + w, bottom = y + h;
        string_view remaining = line;
        y += font * 0.55f;
        while (!remaining.empty() && y < bottom) {
            if (remaining.front() == '\n') {
                x = left;
                y += font * 1.65f;
                remaining.remove_prefix(1);
            } else if (remaining.front() == space) {
                if (remaining.size() < 2)
                    return;
                x += font * (remaining[1] - 32) / 24.f;
                remaining.remove_prefix(2);
            } else if (remaining.front() == ruby) {
                size_t n = remaining.find(end);
                if (n < 3 || n == string_view::npos)
                    return;
                float size = font * (remaining[1] - 32) / 24.f;
                auto note = remaining.substr(2, n - 2);
                float pos = x + (font - advance(note) * size) / 2;
                emit(note, pos, y - size, size, right - pos);
                remaining.remove_prefix(n + 1);
            } else {
                auto run = remaining.substr(0, remaining.find_first_of("\n\x1c\x1e"));
                emit(run, x, y, font, right - x);
                x += advance(run) * font;
                remaining.remove_prefix(run.size());
            }
        }
    }
};
} // namespace supernekox
