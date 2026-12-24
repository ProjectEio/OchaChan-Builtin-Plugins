#pragma once
#include "layout.hpp"
namespace kscript {
struct Arguments {
    const Values &values;
    int at(size_t i) const {
        int n;
        return i < values.size() && values[i].number(n) ? n : INT32_MIN;
    }
    string str(size_t i) const {
        return i < values.size() && values[i].stringType() ? values[i].str() : string();
    }
    bool numbers(size_t count) const {
        if (count > values.size())
            return false;
        for (size_t i = 0; i < count; ++i)
            if (at(i) == INT32_MIN)
                return false;
        return true;
    }
};
struct Machine : Layout {
    // Command with operands evaluated in a nested expression.
    bool query(unsigned op, const Values &values, Value &result) {
        Arguments args{values};
        int a = args.at(0), b = args.at(1);
        if (op == 65) {
            result = 0;
            return true;
        }
        if (op == 86 || op == 90) {
            if (!range(a, 8))
                return false;
            result = pressed ? 1 : 0;
            return true;
        }
        if (op == 89) {
            string s = args.str(0);
            if (s.empty())
                return false;
            for (char &c : s)
                if (c >= 'a' && c <= 'z')
                    c = char(c - 32);
            result = std::move(s);
            return true;
        }
        if (!channel(a, b))
            return false;
        if (op == 61) {
            auto path = lower(args.str(2));
            if (!identifier(path) || !game->animation(path))
                return false;
            auto &layer = layers[{a, b}];
            layer = {};
            layer.clip = path;
            layer.time = clock;
            result = 1;
            return true;
        }
        auto it = layers.find({a, b});
        if (it == layers.end()) {
            result = 0;
            return op == 34 || op == 37 || op == 54 || op == 63 || op == 73 || op == 74;
        }
        auto &l = it->second;
        switch (op) {
        case 34:
            result = int(l.alpha.ms != 0);
            return true;
        case 37:
            result = int(l.x.ms || l.y.ms);
            return true;
        case 54:
            result = int(l.maskMs > 0);
            return true;
        case 63:
            result = int(!l.clip.empty() && l.visible && l.time == clock);
            return true;
        case 73:
            result = int(l.x.ms || l.y.ms || l.w.ms || l.h.ms);
            return true;
        case 74: {
            int index = args.at(2);
            if (!range(index, 3))
                return false;
            result = int(l.enabled[index]);
            return true;
        }
        default:
            return false;
        }
    }
    bool pressed = false;
    string fadeMask;
    int cursor = 0;
    map<int, array<int, 4>> navigation;
    bool command(unsigned op, const Values &values) {
        Arguments a{values};
        int g = a.at(0), i = a.at(1), j = a.at(2), k = a.at(3), m = a.at(4);
        if (op == 13) {
            if (!delay)
                delay = max(16u, animation());
            page = Page::Timer;
            pressed = false;
            return true;
        }
        if (op == 18)
            return range(i, 1) && sound(0, a.str(0), i == 0);
        if (op == 19) {
            if (!range(g, 60000))
                return false;
            if (g)
                tracks[0].fade = g;
            else
                tracks[0] = {{}, ++serial};
            return true;
        }
        if (op == 21) {
            if (!range(i, 3) || !range(j, 1))
                return false;
            return sound(i + 2, a.str(0), j != 0);
        }
        if (op == 22) {
            if (!range(i, 3) || !identifier(a.str(0)))
                return false;
            auto key = lower(a.str(0)) + ".ogg";
            for (int bus = 2; bus < 6; ++bus)
                if (tracks[bus].file == key) {
                    if (i)
                        tracks[bus].fade = i;
                    else
                        tracks[bus] = {{}, ++serial};
                }
            return true;
        }
        if (op == 23) {
            if (!range(g, 255) || a.str(2).empty() || !sound(1, a.str(1), false, true))
                return false;
            speaker = g;
            text = a.str(2);
            voice = tracks[1].file;
            return true;
        }
        if (op == 24) {
            if (text.empty())
                return false;
            page = Page::Dialogue;
            return true;
        }
        if (op == 25) {
            if (!channel(g, i))
                return false;
            depth[g] = i;
            return true;
        }
        if (op == 45) {
            if (past.size() >= 2048)
                return false;
            past.push_back(layers);
            capture = unsigned(past.size());
            return true;
        }
        if (op == 47) {
            mask.clear();
            navigation.clear();
            return true;
        }
        if (op == 48) {
            auto name = lower(a.str(0));
            if (!identifier(name))
                return false;
            mask = name + ".ksl";
            return game->mask(mask);
        }
        if (op == 49) {
            if (!range(g, 255) || !range(i, 255) || !range(j, 255) || !range(k, 255) ||
                !range(m, 255))
                return false;
            navigation[g] = {i, j, k, m};
            return true;
        }
        if (op == 50) {
            if (!range(g, 255))
                return false;
            cursor = g;
            return true;
        }
        if (op == 51) {
            if (pressed) {
                globals[1] = 1;
                return true;
            }
            return options();
        }
        if (op == 55) {
            if (!range(g) || !range(i, 1))
                return false;
            if (i)
                viewed.insert(g);
            else
                viewed.erase(g);
            return true;
        }
        if (op == 57) {
            if (!range(g, 60000))
                return false;
            if (g) {
                delay = g;
                page = Page::Timer;
            }
            return true;
        }
        if (op == 58 || op == 59) {
            if (!range(g, 2))
                return false;
            window = op == 58;
            return true;
        }
        if (op == 60) {
            mask.clear();
            navigation.clear();
            return true;
        }
        if (op == 67) {
            if (!range(g, 255))
                return false;
            speaker = g;
            return true;
        }
        if (op == 68 || op == 69)
            return true;
        if (op == 70) {
            if (!range(g, 255) || !range(i, 1))
                return false;
            visible[g] = i != 0;
            return true;
        }
        if (op == 75) {
            if (!channel(g, i))
                return false;
            depth[g] = i;
            return true;
        }
        if (!channel(g, i))
            return false;
        if (op == 27)
            return image(g, i, a.str(2));
        if (op == 28 || op == 64) {
            layers.erase({g, i});
            return true;
        }
        if (op == 30) {
            if (!a.numbers(7) || !range(j, 8192) || !range(k, 8192) || !j || !k || !range(m, 255) ||
                !range(a.at(5), 255) || !range(a.at(6), 255))
                return false;
            auto &l = layers[{g, i}];
            l = {};
            l.w.to = j;
            l.h.to = k;
            l.fill = 0xff000000u | u32(m) | (u32(a.at(5)) << 8) | (u32(a.at(6)) << 16);
            l.visible = true;
            return true;
        }
        if (op == 46) {
            if (!capture)
                return false;
            auto &l = layers[{g, i}];
            l = {};
            l.snapshot = capture;
            l.visible = true;
            capture = 0;
            return true;
        }
        auto it = layers.find({g, i});
        if (it == layers.end())
            return false;
        auto &l = it->second;
        switch (op) {
        case 29:
        case 62:
            l.visible = true;
            l.time = clock;
            break;
        case 31:
            if (!rangeSigned(j) || !rangeSigned(k))
                return false;
            l.x = {j, j};
            l.y = {k, k};
            break;
        case 32:
            if (!range(j, 1))
                return false;
            l.visible = j != 0;
            break;
        case 33:
            if (!range(j, 255) || !range(k, 255) || !range(m, 60000))
                return false;
            l.alpha = {j, k, unsigned(m)};
            break;
        case 36:
        case 72:
        case 79:
        case 80: {
            if (!a.numbers(7) || !rangeSigned(j) || !rangeSigned(k) || !rangeSigned(m) ||
                !rangeSigned(a.at(5)) || !range(a.at(6), 60000))
                return false;
            unsigned duration = unsigned(a.at(6));
            if (op == 72 || op == 79) {
                l.w = {j, m, duration};
                l.h = {k, a.at(5), duration};
            } else {
                l.x = {j, m, duration};
                l.y = {k, a.at(5), duration};
            }
            break;
        }
        case 39:
            if (!rangeSigned(j) || (values.size() > 3 && !rangeSigned(k)))
                return false;
            l.dx = j;
            l.dy = values.size() > 3 ? k : 0;
            break;
        case 41:
        case 43:
        case 44:
            if (!range(j, 3))
                return false;
            l.enabled[j] = op != 43;
            break;
        case 53: {
            if (!a.str(2).empty())
                fadeMask = lower(a.str(2)) + ".ksl";
            else if (range(j, 999))
                fadeMask = "fm" + to_string(1000 + j).substr(1) + ".ksl";
            else
                return false;
            if (!range(k, 60000) || !game->mask(fadeMask))
                return false;
            l.transition = fadeMask;
            l.maskMs = unsigned(k);
            break;
        }
        case 76:
            if (!range(j, 255) || !range(k, 255) || !range(m, 255))
                return false;
            l.color = 0xff000000u | u32(j) | u32(k) << 8 | u32(m) << 16;
            break;
        case 81:
            if (!range(j, 255) || !range(k, 1))
                return false;
            l.flip = k != 0;
            break;
        case 82:
            if (!range(j, 1))
                return false;
            l.flip = j != 0;
            break;
        default:
            return false;
        }
        return true;
    }
    vector<map<pair<int, int>, Picture>> past;
    unsigned capture = 0;
    map<int, bool> visible;
    static bool rangeSigned(int n) { return n >= -16384 && n <= 16384; }
};
} // namespace kscript
