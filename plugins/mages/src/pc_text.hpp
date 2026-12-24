#pragma once
#include "script.hpp"
#include "pc_layout.hpp"

namespace ocha::mages {
// Strings in SC3 are glyph indices. In particular a zero low byte is not a
// terminator and a low byte of 1 or 2 is not a speaker delimiter.
struct PcText {
    vector<string> system, startup;
    void read(const Package &arc) {
        for (auto &[id, file] : arc.scripts) {
            bool menu = file == "_system.scx";
            if (!menu && file != "_startup_win.scx")
                continue;
            Sc3 code;
            if (!code.open(arc.read("script/" + to_string(id), 256 << 10)))
                continue;
            auto &lines = menu ? system : startup;
            u32 count = (code.heap - code.strings) / 4;
            if (count > 1024)
                continue;
            lines.resize(count);
            for (u32 i = 0; i < count; ++i) {
                auto index = &code.bytes[code.strings + 4 * i];
                u32 a = le(index), b = i + 1 < count ? le(index + 4) : u32(code.bytes.size());
                if (a < code.heap || b <= a || b > code.bytes.size() || b - a > 1024)
                    continue;
                auto from = code.bytes.data();
                if (!glyphs(from + a, from + b, lines[i]))
                    lines[i].clear();
            }
        }
    }
    const string &get(size_t i, bool start = false) const {
        static const string empty;
        auto &v = start ? startup : system;
        return i < v.size() ? v[i] : empty;
    }
    static string glyph(int id) {
        return {char(128 + (id >> 8)), char(id & 255)};
    }
    static string latin(string_view text, bool wide = false) {
        string out;
        for (char c : text) {
            int id = c >= '0' && c <= '9' ? c - '0' + 1
                     : c >= 'A' && c <= 'Z' ? c - 'A' + 11
                     : c >= 'a' && c <= 'z' ? c - 'a' + 37 : 63;
            if (id != 63 && wide)
                id += 127;
            switch (c) {
            case '/': id = 64; break;
            case ':': id = 65; break;
            case '-': id = 66; break;
            case '!': id = 68; break;
            case '?': id = 69; break;
            case '.': id = 71; break;
            case '@': id = 72; break;
            case '#': id = 73; break;
            case '%': id = 74; break;
            case '(': id = 78; break;
            case ')': id = 79; break;
            case '+': id = 80; break;
            case '*': id = 76; break;
            default: break;
            }
            out += glyph(id);
        }
        return out;
    }
    static bool hasRuby(string_view line) {
        // The same byte can occur in the low half of a glyph index.
        for (size_t i=0;i<line.size();) {
            u8 tag=u8(line[i++]);
            if (tag==9) return true;
            if (tag>=128 || tag==4) ++i;
        }
        return false;
    }
    static int phoneAdvance(unsigned id, int size=48) {
        return id>0 && id<128 ? size/2 : size;
    }
    static int advance(unsigned id, int size = 48) {
        return id < std::size(layout::advance) ? (layout::advance[id] * size + 16) / 32 : size;
    }
    static pair<string,string> split(string_view line) {
        string name, body;
        bool actor = false;
        for (size_t i = 0; i < line.size();) {
            u8 tag = line[i];
            if (tag == 1 || tag == 2) {
                actor = tag == 1;
                ++i;
                continue;
            }
            size_t n = tag >= 128 || tag == 4 ? 2 : 1;
            if (i + n > line.size())
                return {};
            (actor ? name : body).append(line.substr(i, n));
            i += n;
        }
        return {name, body};
    }
};
} // namespace ocha::mages
