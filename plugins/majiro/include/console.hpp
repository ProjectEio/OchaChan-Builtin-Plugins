#pragma once
#include "pages.hpp"
#include <charconv>

namespace ocha::majiro {
// Console settings use ordered records. They are swapped by console_renewal
// along with the font metrics, cursor strip and button rectangles.
struct Console {
    string name;
    string normal, selected, pressed, face, advance, fast, autoPlay;
    Box message, speaker;
    array<Box, 11> buttons{};
    int size = 0, nameSize = 0;
    int cursorX = 0, cursorY = 0, interval = 0, indicatorX = 0, indicatorY = 0;
    unsigned cells = 0;
    static string_view trim(string_view s) {
        auto lo = s.find_first_not_of(" \t\r\n");
        if (lo == s.npos)
            return {};
        return s.substr(lo, s.find_last_not_of(" \t\r\n") - lo + 1);
    }
    static vector<int> numbers(string_view s) {
        vector<int> row;
        while (!s.empty()) {
            auto comma = s.find(',');
            auto word = trim(s.substr(0, comma));
            int value = 0;
            if (word.empty() || row.size() >= 16)
                return {};
            auto parsed = from_chars(word.data(), word.data() + word.size(), value);
            if (parsed.ec != errc{} || parsed.ptr != word.data() + word.size() || value < -65536 ||
                value > 65536)
                return {};
            row.push_back(value);
            if (comma == s.npos)
                break;
            s.remove_prefix(comma + 1);
        }
        return row;
    }
    bool load(const Archive &arc, string file) {
        file = resourceName(std::move(file));
        if (file.empty())
            return false;
        if (!file.ends_with(".cfg"))
            file += ".cfg";
        if (name == file)
            return true;
        auto data = arc.config(file);
        vector<string_view> rows;
        string_view text = data;
        while (!text.empty() && rows.size() < 64) {
            auto end = text.find('\n');
            auto row = text.substr(0, end);
            row = trim(row.substr(0, row.find("//")));
            if (!row.empty())
                rows.push_back(row);
            if (end == text.npos)
                break;
            text.remove_prefix(end + 1);
        }
        if (rows.size() < 42 || rows[41] != "CHECK_END")
            return false;
        auto image = [&](int i) {
            auto key = resourceName(string(trim(rows[i].substr(0, rows[i].find(',')))));
            auto dot = key.rfind('.');
            if (dot != key.npos && arc.hasImage(key.substr(0, dot)))
                key.resize(dot);
            return !key.empty() && key != "null" && arc.hasImage(key) ? key : string{};
        };
        auto rect = [&](int i) {
            auto v = numbers(rows[i]);
            if (v.size() != 4 || v[2] <= 0 || v[3] <= 0)
                return Box{};
            return Box{v[0], v[1], v[2], v[3]};
        };
        auto font = numbers(rows[5]), speakerFont = numbers(rows[7]);
        if (font.empty() || font[0] < 6 || font[0] > 160)
            return false;
        Console next;
        next.name = std::move(file);
        next.normal = image(0);
        next.selected = image(1);
        next.pressed = image(2);
        next.face = image(3);
        next.size = font[0];
        next.nameSize = speakerFont.empty() ? next.size : clamp(speakerFont[0], 6, 160);
        next.message = rect(9);
        next.speaker = rect(13);
        if (next.normal.empty() || !next.message.valid())
            return false;
        for (size_t i = 0; i < next.buttons.size(); ++i)
            next.buttons[i] = rect(24 + int(i));
        auto cursor = numbers(rows[15]);
        next.advance = image(14);
        if (!next.advance.empty() && cursor.size() >= 4 && cursor[2] > 0 && cursor[2] <= 256 &&
            cursor[3] > 0) {
            next.cursorX = cursor[0];
            next.cursorY = cursor[1];
            next.cells = unsigned(cursor[2]);
            next.interval = cursor[3];
        }
        auto indicator = numbers(rows[36]);
        if (indicator.size() == 2) {
            next.indicatorX = indicator[0];
            next.indicatorY = indicator[1];
            next.fast = image(37);
            next.autoPlay = image(38);
        }
        *this = std::move(next);
        return true;
    }
};
} // namespace ocha::majiro
