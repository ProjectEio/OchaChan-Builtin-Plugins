#pragma once
#include "runtime/io.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <span>
#include <string>
#include <vector>

// SWF packs geometry most-significant bit first, and aligned words little endian.
namespace flash {
using namespace ocha::runtime;
using std::string;
using std::vector;
struct Bits {
    std::span<const u8> data;
    size_t bit = 0;
    bool good = true;
    size_t pos() const { return (bit + 7) / 8; }
    size_t left() const { return data.size() - pos(); }
    void align() { bit = pos() * 8; }
    u32 take(unsigned n) {
        if (n > 32 || bit + n > data.size() * 8) {
            good = false;
            return 0;
        }
        u32 out = 0;
        while (n--) {
            out = (out << 1) | ((data[bit / 8] >> (7 - (bit & 7))) & 1);
            ++bit;
        }
        return out;
    }
    int signedBits(unsigned n) {
        if (!n)
            return 0;
        u32 raw = take(n), sign = 1u << (n - 1);
        return int((raw ^ sign) - sign);
    }
    Bits block(size_t n) {
        if (n > left()) {
            good = false;
            return {{}, 0, false};
        }
        auto sub = data.subspan(pos(), n);
        bit = (pos() + n) * 8;
        return {sub};
    }
    u32 byte() { return take(8); }
    u32 word() {
        auto a = byte();
        return a | (byte() << 8);
    }
    u32 dword() {
        auto a = word();
        return a | (word() << 16);
    }
    string text() {
        string s;
        while (auto c = byte()) {
            if (s.size() >= 2048) {
                good = false;
                break;
            }
            s += char(c);
        }
        return s;
    }
    u32 color(bool alpha) {
        auto r = byte(), g = byte(), b = byte(), a = alpha ? byte() : 255u;
        return r | (g << 8) | (b << 16) | (a << 24);
    }
    struct Rect {
        int x0, x1, y0, y1;
    };
    Rect rect() {
        u32 n = take(5);
        Rect rect{signedBits(n), signedBits(n), signedBits(n), signedBits(n)};
        align();
        return rect;
    }
    // Color multipliers and offsets are only supported at their neutral values.
    bool neutral(bool alpha) {
        bool offset = take(1), mult = take(1);
        u32 n = take(4);
        for (int i = 0; mult && i < (alpha ? 4 : 3); ++i)
            if (signedBits(n) != 256)
                return false;
        for (int i = 0; offset && i < (alpha ? 4 : 3); ++i)
            if (signedBits(n) != 0)
                return false;
        align();
        return good;
    }
};

struct Point {
    double x = 0, y = 0;
};
struct Matrix {
    double a = 1, b = 0, c = 0, d = 1, x = 0, y = 0;
    Point operator()(Point p) const { return {a * p.x + c * p.y + x, b * p.x + d * p.y + y}; }
    Matrix then(const Matrix &m) const {
        auto p = (*this)({m.x, m.y});
        return {a * m.a + c * m.b, b * m.a + d * m.b, a * m.c + c * m.d, b * m.c + d * m.d, p.x, p.y};
    }
    void read(Bits &r) {
        if (r.take(1)) {
            auto n = r.take(5);
            a = r.signedBits(n) / 65536.;
            d = r.signedBits(n) / 65536.;
        }
        if (r.take(1)) {
            auto n = r.take(5);
            b = r.signedBits(n) / 65536.;
            c = r.signedBits(n) / 65536.;
        }
        auto n = r.take(5);
        x = r.signedBits(n);
        y = r.signedBits(n);
        r.align();
    }
};
struct Edge {
    Point a, b;
};
struct Fill {
    u32 color;
    vector<Edge> edges;
    double stroke = 0;
};
struct Shape {
    vector<Fill> paint;
    bool read(Bits &r, int version, unsigned &budget) {
        r.rect();
        if (version == 4) {
            r.rect();
            r.byte();
        }
        auto count = [&] {
            auto n = r.byte();
            return n == 255 && version >= 2 ? r.word() : n;
        };
        auto fills = count();
        if (fills > 512)
            return false;
        for (u32 i = 0; i < fills; ++i) {
            if (r.byte() != 0)
                return false; // Solid fills.
            paint.push_back({r.color(version >= 3), {}});
        }
        auto strokes = count();
        if (strokes > 512)
            return false;
        for (u32 i = 0; i < strokes; ++i) {
            auto width = r.word();
            if (version == 4) {
                auto flags = r.word();
                if (flags & 8)
                    return false; // Filled stroke
                if ((flags & 48) == 32)
                    r.word();
            }
            paint.push_back({r.color(version >= 3), {}, double(std::max(1u, width))});
        }
        u32 nf = r.take(4), nl = r.take(4), fill0 = 0, fill1 = 0, line = 0;
        Point start;
        auto edge = [&](Point end) {
            if (budget) {
                --budget;
                if (fill0 && fill0 != fill1)
                    paint[fill0 - 1].edges.push_back({start, end});
                if (fill1 && fill0 != fill1)
                    paint[fill1 - 1].edges.push_back({end, start});
                if (line)
                    paint[fills + line - 1].edges.push_back({start, end});
            }
            start = end;
        };
        while (r.good && budget) {
            if (!r.take(1)) {
                auto flags = r.take(5);
                if (!flags) {
                    r.align();
                    return r.good && r.left() == 0;
                }
                if (flags & 16)
                    return false;
                if (flags & 1) {
                    auto n = r.take(5);
                    start = {double(r.signedBits(n)), double(r.signedBits(n))};
                }
                if (flags & 2)
                    fill0 = r.take(nf);
                if (flags & 4)
                    fill1 = r.take(nf);
                if (flags & 8)
                    line = r.take(nl);
                if (fill0 > fills || fill1 > fills || line > strokes)
                    return false;
                continue;
            }
            bool straight = r.take(1);
            auto n = r.take(4) + 2;
            if (straight) {
                bool both = r.take(1), vertical = !both && r.take(1);
                auto p = start;
                if (!vertical)
                    p.x += r.signedBits(n);
                if (both || vertical)
                    p.y += r.signedBits(n);
                edge(p);
            } else {
                Point a = start;
                Point b{a.x + r.signedBits(n), a.y + r.signedBits(n)};
                Point c{b.x + r.signedBits(n), b.y + r.signedBits(n)};
                for (int i = 1; i <= 12; ++i) {
                    double t = i / 12., u = 1 - t;
                    edge({u * u * a.x + 2 * u * t * b.x + t * t * c.x,
                          u * u * a.y + 2 * u * t * b.y + t * t * c.y});
                }
            }
        }
        return false;
    }
};

struct Canvas {
    int w, h;
    u32 *pixels;
    int hitX = -1, hitY = -1;
    bool hit = false;
    int budget = 8000000;
    void span(int y, double x1, double x2, u32 color) {
        if (y < 0 || y >= h || budget <= 0)
            return;
        int l = int(std::clamp(std::ceil(x1 - .5), 0., double(w)));
        int r = int(std::clamp(std::ceil(x2 - .5), 0., double(w)));
        if (l >= r)
            return;
        if (!pixels) {
            hit |= y == hitY && l <= hitX && hitX < r;
            return;
        }
        budget -= r - l;
        u32 *row = pixels + y * w;
        const u32 alpha = color >> 24;
        if (alpha == 255) {
            std::fill(row + l, row + r, color);
            return;
        }
        for (int x = l; x < r; ++x) {
            auto channel = [&](int shift) {
                return ((((row[x] >> shift) & 255) * (255 - alpha) + ((color >> shift) & 255) * alpha) /
                        255)
                       << shift;
            };
            row[x] = channel(0) | channel(8) | channel(16) | 0xff000000u;
        }
    }
    bool draw(const Shape &shape, const Matrix &m) {
        for (const auto &style : shape.paint) {
            if (style.edges.empty())
                continue;
            if ((budget -= h) <= 0)
                return false;
            vector<vector<double>> scan(h);
            for (const auto &edge : style.edges) {
                Point a = m(edge.a), b = m(edge.b);
                if (b.y < a.y)
                    std::swap(a, b);
                double radius =
                    style.stroke ? std::max(.5, style.stroke * std::hypot(m.a, m.b) * .5) : 0;
                auto bound = [&](double v) {
                    return int(std::clamp(std::ceil(v - .5), 0., double(h)));
                };
                int first = bound(a.y - radius), last = bound(b.y + radius);
                if (!pixels) {
                    first = std::max(first, hitY);
                    last = std::min(last, hitY + 1);
                }
                if ((budget -= std::max(0, last - first) + 1) <= 0)
                    return false;
                for (int y = first; y < last; ++y) {
                    auto at = [&](double v) {
                        return a.x + (b.x - a.x) * std::clamp((v - a.y) / (b.y - a.y), 0., 1.);
                    };
                    if (!radius)
                        scan[y].push_back(at(y + .5));
                    else {
                        double x1 = a.x, x2 = b.x;
                        if (b.y > a.y) {
                            x1 = at(y + .5 - radius);
                            x2 = at(y + .5 + radius);
                        }
                        span(y, std::min(x1, x2) - radius, std::max(x1, x2) + radius, style.color);
                    }
                }
            }
            for (int y = 0; y < h; ++y) {
                auto &xs = scan[y];
                std::sort(xs.begin(), xs.end());
                for (size_t i = 1; i < xs.size(); i += 2)
                    span(y, xs[i - 1], xs[i], style.color);
            }
        }
        return budget > 0;
    }
};
} // namespace flash
