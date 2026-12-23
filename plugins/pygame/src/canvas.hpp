#pragma once
#include "program.hpp"
#include "runtime/native_output.hpp"
namespace pygame {
struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
    bool hit(const Rect &r) const {
        return x < r.x + r.w && x + w > r.x && y < r.y + r.h && y + h > r.y;
    }
};
struct Value {
    enum Type { Number, Text, Tuple, Rectangle, Display, Clock, Keys, Event } type = Number;
    double n = 0;
    string str;
    vector<double> items;
    shared_ptr<Rect> rect;
    Value(double number = 0) : n(number) {}
    explicit Value(Type kind) : type(kind) {}
    explicit Value(string s) : type(Text), str(std::move(s)) {}
    Value(initializer_list<double> list) : type(Tuple), items(list) {}
    explicit Value(Rect r) : type(Rectangle), rect(make_shared<Rect>(r)) {}
};
struct Canvas : Program {
    ocha::runtime::Output out;
    int pixelsLeft = 0;
    bool drawn = false, flipped = false;
    int integer(double n) {
        if (!isfinite(n) || abs(n) > 10000000) {
            fail("数值超出范围");
            return 0;
        }
        return int(n);
    }
    int num(const Value &v) {
        if (v.type != Value::Number) {
            fail("需要数值");
            return 0;
        }
        return integer(v.n);
    }
    Rect asRect(const Value &v) {
        if (v.rect)
            return *v.rect;
        if (v.items.size() == 4)
            return {integer(v.items[0]), integer(v.items[1]), integer(v.items[2]),
                    integer(v.items[3])};
        fail("需要矩形");
        return {};
    }
    uint32_t color(const Value &v) {
        if (v.type == Value::Text) {
            static const unordered_map<string, uint32_t> palette = {
                {"red", 255},         {"blue", 0xff0000},   {"black", 0},
                {"white", 0xffffff},  {"green", 0x00ff00},  {"cyan", 0xffff00},
                {"orange", 0x00a5ff}, {"yellow", 0x00ffff}, {"magenta", 0xff00ff},
                {"gray", 0xbebebe},   {"grey", 0xbebebe},   {"lightgrey", 0xd3d3d3}};
            auto it = palette.find(v.str);
            if (it != palette.end())
                return 0xff000000 | it->second;
            if (v.str.starts_with("grey") || v.str.starts_with("gray")) {
                char *end = nullptr;
                auto level = strtol(v.str.c_str() + 4, &end, 10);
                if (!*end && level >= 0 && level <= 100)
                    return 0xff000000 | uint32_t((level * 255 + 50) / 100) * 0x010101;
            }
        } else if (v.items.size() == 3 || v.items.size() == 4) {
            uint32_t c = 0xff000000;
            for (int i = 0; i < 3; ++i) {
                if (!(v.items[i] >= 0 && v.items[i] <= 255))
                    fail("颜色超出范围");
                else
                    c |= uint32_t(v.items[i]) << (8 * i);
            }
            return c;
        }
        fail("不支持的颜色");
        return 0;
    }
    void shape(Rect r, uint32_t c, bool ellipse, int border = 0) {
        if (r.w <= 0 || r.h <= 0)
            return;
        int l = max(0, r.x), t = max(0, r.y), right = min(int(out.width), r.x + r.w),
            bottom = min(int(out.height), r.y + r.h);
        if (l >= right || t >= bottom)
            return;
        pixelsLeft -= (right - l) * (bottom - t);
        if (pixelsLeft < 0) {
            fail("绘图量超限");
            return;
        }
        for (int y = t; y < bottom; ++y) {
            auto row = out.pixels.data() + size_t(y) * out.width;
            if (!ellipse && !border) {
                fill(row + l, row + right, c);
                continue;
            }
            for (int x = l; x < right; ++x) {
                if (ellipse) {
                    double dx = (2. * (x - r.x) + 1 - r.w) / r.w,
                           dy = (2. * (y - r.y) + 1 - r.h) / r.h;
                    if (dx * dx + dy * dy > 1)
                        continue;
                } else if (border && x >= r.x + border && x < r.x + r.w - border &&
                           y >= r.y + border && y < r.y + r.h - border)
                    continue;
                row[x] = c;
            }
        }
        drawn = true;
    }
    void line(const Value &a, const Value &b, uint32_t color, bool smooth) {
        if (a.items.size() != 2 || b.items.size() != 2) {
            fail("无效线段");
            return;
        }
        double x = a.items[0], y = a.items[1], dx = b.items[0] - x, dy = b.items[1] - y;
        auto steps = max(abs(integer(dx)), abs(integer(dy)));
        if (steps > 32768 || (pixelsLeft -= steps + 1) < 0) {
            fail("线段过长");
            return;
        }
        auto plot = [&](int px, int py, double w) {
            if (px < 0 || py < 0 || unsigned(px) >= out.width || unsigned(py) >= out.height ||
                w <= 0)
                return;
            auto &dest = out.pixels[size_t(py) * out.width + px];
            if (w >= 1)
                dest = color;
            else {
                uint32_t c = 0xff000000;
                for (int shift = 0; shift < 24; shift += 8)
                    c |= uint32_t(((dest >> shift) & 255) * (1 - w) + ((color >> shift) & 255) * w)
                         << shift;
                dest = c;
            }
        };
        for (int i = 0; i <= steps; ++i) {
            auto px = x + dx * i / max(steps, 1), py = y + dy * i / max(steps, 1);
            if (!smooth)
                plot(integer(round(px)), integer(round(py)), 1);
            else if (abs(dx) >= abs(dy)) {
                auto k = integer(floor(py));
                plot(integer(round(px)), k, 1 - py + k);
                plot(integer(round(px)), k + 1, py - k);
            } else {
                auto k = integer(floor(px));
                plot(k, integer(round(py)), 1 - px + k);
                plot(k + 1, integer(round(py)), px - k);
            }
        }
        drawn = true;
    }
    Value draw(const string &fn, const vector<Value> &a) {
        if (a.size() < 3 || a[0].type != Value::Display) {
            fail("绘图参数不正确");
            return {};
        }
        auto c = color(a[1]);
        if (fn == "rect" || fn == "ellipse") {
            auto r = asRect(a[2]);
            if (a.size() != 3 && (a.size() != 4 || fn != "rect"))
                fail("未实现的图形参数");
            shape(r, c, fn == "ellipse", a.size() == 4 ? num(a[3]) : 0);
            return Value(r);
        }
        if (a.size() != 4 || a[2].items.size() != 2) {
            fail("未实现的绘图参数");
            return {};
        }
        if (fn == "circle") {
            auto radius = num(a[3]);
            Rect r{integer(a[2].items[0]) - radius, integer(a[2].items[1]) - radius, radius * 2,
                   radius * 2};
            shape(r, c, true);
            return Value(r);
        }
        line(a[2], a[3], c, fn == "aaline");
        return {};
    }
};
} // namespace pygame
