#pragma once
#include "machine.hpp"

namespace ism {
// Slot -1 is the off-screen work bitmap. Positive screen layers are drawn
// back to front. The sheet slots above 29 are sources for cropped copies.
struct Canvas : Machine {
    struct Motion {
        int from = 0, to = 0;
        u64 start = 0;
        u32 length = 0;
        int at(u64 time) const {
            if (!length || time >= start + length)
                return to;
            if (time <= start)
                return from;
            return from + int(int64_t(to - from) * int64_t(time - start) / length);
        }
        void set(int target, u64 now, u32 duration = 0) {
            from = at(now);
            to = target;
            start = now;
            length = duration;
        }
    };
    struct Plane {
        Image bitmap;
        Motion x, y, opacity{100, 100};
        bool pixels = false;
        int fill = 0;
        u32 color = 0;
        u64 start = 0;
        u32 cross = 0;
    };
    map<int, Plane> layers;
    u32 width = 1280, height = 720;
    size_t allocatedPixels = 0;
    u64 painted = 0;
    bool dirty = true;
    static bool valid(int slot) { return slot >= -1 && slot <= 128; }
    static bool position(int x, int y) {
        return x >= -32768 && x <= 32767 && y >= -32768 && y <= 32767;
    }
    static bool dims(int w, int h) {
        return w > 0 && h > 0 && w <= 8192 && h <= 8192 && u64(w) * h <= 8u << 20;
    }
    static bool screen(int slot) { return slot >= 0 && slot <= 29; }
    template <size_t N> bool takeAll(int (&a)[N]) {
        for (size_t i = N; i > 0; --i)
            if (!take(a[i - 1]))
                return false;
        return true;
    }
    bool replace(int slot, Image img) {
        auto &old = layers[slot].bitmap;
        size_t n = allocatedPixels - old.rgba.size() + img.rgba.size();
        if (n > 32u << 20)
            return fail("ISM 图层总像素超限");
        allocatedPixels = n;
        old = std::move(img);
        dirty = true;
        return true;
    }
    bool reserve(int slot, int w, int h) {
        if (!valid(slot) || !dims(w, h))
            return false;
        layers[slot].pixels = false;
        return replace(slot, {u32(w), u32(h), vector<u32>(size_t(w) * h)});
    }
    bool resolve(const string &raw, string &path, string_view a, string_view b) {
        if (raw.empty() || raw.size() > 1024 || raw.find(char(0)) != string::npos)
            return false;
        path = resourceName(utf8(raw));
        if (!ocha_valid_path(path.c_str()))
            return false;
        if (path.ends_with(a) || path.ends_with(b))
            return program->find(path) != nullptr;
        auto first = path + string(a), second = path + string(b);
        bool one = program->find(first) != nullptr, two = program->find(second) != nullptr;
        if (one == two)
            return false;
        path = one ? first : second;
        return true;
    }
    static u32 over(u32 dst, u32 src, u32 opacity = 255) {
        u32 a = ((src >> 24) * opacity + 127) / 255;
        if (a == 255)
            return src;
        if (!a)
            return dst;
        u32 b = ((dst >> 24) * (255 - a) + 127) / 255;
        u32 alpha = a + b;
        u32 c = alpha << 24;
        for (int shift : {0, 8, 16}) {
            u32 value =
                (((src >> shift) & 255) * a + ((dst >> shift) & 255) * b + alpha / 2) / alpha;
            c |= value << shift;
        }
        return c;
    }
    // All coordinates have first been bounded to signed 16 bits, so clipping
    // negative origins never relies on unsigned wraparound.
    static void copyRect(Image &dst, int x, int y, const Image &src, int sx, int sy, int w, int h,
                         bool blend, u32 alpha = 255) {
        int left = max({0, -x, -sx}), top = max({0, -y, -sy});
        int right = min({w, int(dst.w) - x, int(src.w) - sx});
        int bottom = min({h, int(dst.h) - y, int(src.h) - sy});
        if (right <= left || bottom <= top || !alpha)
            return;
        for (int row = top; row < bottom; ++row) {
            auto s = src.rgba.data() + (sy + row) * src.w + (sx + left);
            auto d = dst.rgba.data() + (y + row) * dst.w + (x + left);
            if (!blend)
                copy_n(s, right - left, d);
            else
                for (int i = left; i < right; ++i, ++d, ++s)
                    *d = over(*d, *s, alpha);
        }
    }
    bool bitmap() {
        int slot, x, y, alpha, mode;
        string raw;
        if (!take(mode) || !take(alpha) || !take(y) || !take(x) || !take(raw) || !take(slot) ||
            !valid(slot) || !position(x, y) || (alpha != -1 && alpha != 0) || mode != 7)
            return false;
        auto &plane = layers[slot];
        Image pixels;
        if (!raw.empty()) {
            string path;
            if (!resolve(raw, path, ".png", ".bmp"))
                return fail("ISM 图像引用无法解析");
            if (!loadImage(*program, path, pixels))
                return fail("ISM 图像无法读取 " + path);
            painted += pixels.rgba.size();
        }
        if (!replace(slot, std::move(pixels)))
            return false;
        plane.pixels = !plane.bitmap.rgba.empty();
        plane.x.set(x, ticks);
        plane.y.set(y, ticks);
        plane.cross = 0;
        return push(0);
    }
    bool blit() {
        int a[9];
        if (!takeAll(a))
            return false;
        auto [out, x, y, in, sx, sy, w, h, mode] = a;
        if (!valid(in) || !valid(out) || !position(x, y) || !position(sx, sy) || !dims(w, h) ||
            (mode != 1 && mode != 16) || !layers.contains(in) || layers.at(in).bitmap.rgba.empty())
            return false;
        auto &src = layers.at(in).bitmap;
        if (layers[out].bitmap.rgba.empty() && !reserve(out, int(width), int(height)))
            return false;
        auto &dst = layers[out].bitmap;
        Image snapshot;
        if (in == out)
            snapshot = src;
        copyRect(dst, x, y, in == out ? snapshot : src, sx, sy, w, h, mode == 1);
        if (x < int(dst.w) && y < int(dst.h) && x + w > 0 && y + h > 0 && sx < int(src.w) &&
            sy < int(src.h) && sx + w > 0 && sy + h > 0)
            layers[out].pixels |= layers[in].pixels;
        painted += size_t(w) * h;
        dirty = true;
        return push(0);
    }
    bool movePlane(bool timed) {
        int slot, x, y, method = 0, duration = 0;
        if (timed &&
            (!take(duration) || !take(method) || duration < 0 || duration > 3600000 || method))
            return false;
        if (!take(y) || !take(x) || !take(slot) || !valid(slot) || !position(x, y))
            return false;
        auto &plane = layers[slot];
        plane.x.set(x, ticks, u32(duration));
        plane.y.set(y, ticks, u32(duration));
        dirty = true;
        return push(0);
    }
    bool transition() {
        int a[8];
        if (!takeAll(a))
            return false;
        auto [slot, mode, ms, r, g, b, p, q] = a;
        if (!valid(slot) || ms < 0 || ms > 3600000 || r || g || b || p || q)
            return false;
        auto &plane = layers[slot];
        if (mode == 64 && screen(slot)) {
            if (layers[-1].bitmap.rgba.empty())
                return false;
            plane.start = ticks;
            plane.cross = max(1u, u32(ms));
            if (!ms && !finish(slot))
                return false;
        } else if (mode == 0 || mode == 128) {
            plane.opacity.set(mode ? 100 : 0, ticks);
            plane.opacity.set(mode ? 0 : 100, ticks, u32(ms));
        } else
            return false;
        dirty = true;
        return push(0);
    }
    bool finish(int slot) {
        if (!valid(slot))
            return false;
        auto &plane = layers[slot];
        if (plane.cross) {
            auto &src = layers[-1];
            if (!replace(slot, src.bitmap))
                return false;
            plane.x = src.x;
            plane.y = src.y;
            plane.pixels = src.pixels;
            plane.cross = 0;
        }
        plane.opacity.set(plane.opacity.to, ticks);
        dirty = true;
        return true;
    }
    bool graphics(u8 op) {
        dirty = true;
        int slot, value;
        switch (op) {
        case 0x83:
            if (!take(value) || !take(slot) || !valid(slot) || value < 0 || value > 100)
                return false;
            layers[slot].opacity.set(value, ticks);
            return push(0);
        case 0x84:
        case 0xd2:
            return movePlane(op == 0xd2);
        case 0x86: {
            int bounds[4];
            if (!takeAll(bounds) ||
                any_of(std::begin(bounds), std::end(bounds), [](int i) { return i != -1; }))
                return false;
            return push(0);
        }
        case 0x88:
            return transition();
        case 0x89:
            return take(slot) && finish(slot) && push(0);
        case 0x8c: {
            int x, y, w, h;
            if (!take(h) || !take(w) || !take(y) || !take(x) || x || y || !dims(w, h))
                return false;
            width = u32(w);
            height = u32(h);
            return push(0);
        }
        case 0x8d: {
            int w, h;
            return take(h) && take(w) && take(slot) && reserve(slot, w, h) && push(0);
        }
        case 0x8e: {
            int a[5];
            if (!takeAll(a))
                return false;
            auto [r, g, b, opacity, dst] = a;
            if (!valid(dst) || u32(r) > 255 || u32(g) > 255 || u32(b) > 255 || u32(opacity) > 100)
                return false;
            auto &l = layers[dst];
            l.color = u32(r) | (u32(g) << 8) | (u32(b) << 16);
            l.fill = opacity;
            return push(0);
        }
        case 0x91:
            return blit();
        case 0xd0:
            return bitmap();
        default:
            return false;
        }
    }
    bool animated(u64 time) const {
        for (auto &[key, layer] : layers) {
            if (layer.cross && time < layer.start + layer.cross)
                return true;
            for (auto m : {&layer.x, &layer.y, &layer.opacity})
                if (time < m->start + m->length)
                    return true;
        }
        return false;
    }
    bool visible() const {
        for (auto &[key, layer] : layers)
            if (screen(key) && (layer.pixels || (layer.cross && layers.at(-1).pixels)))
                return true;
        return false;
    }
    void render(Image &out, u64 time) {
        out.w = width;
        out.h = height;
        out.rgba.assign(size_t(width) * height, 0xff000000u);
        auto &global = layers[128];
        int dx = global.x.at(time), dy = global.y.at(time);
        auto draw = [&](const Plane &layer, int alpha) {
            if (!alpha || layer.bitmap.rgba.empty())
                return;
            copyRect(out, dx + layer.x.at(time), dy + layer.y.at(time), layer.bitmap, 0, 0,
                     int(layer.bitmap.w), int(layer.bitmap.h), true, u32(alpha));
        };
        for (auto &[key, layer] : layers)
            if (screen(key)) {
                int alpha = (layer.opacity.at(time) * 255 + 50) / 100;
                if (layer.fill && layer.pixels) {
                    for (auto &color : out.rgba)
                        color =
                            over(color, 0xff000000u | layer.color, u32(layer.fill * alpha / 100));
                }
                if (layer.cross) {
                    u64 dt = time > layer.start ? time - layer.start : 0;
                    int amount = int(min<u64>(255, dt * 255 / layer.cross));
                    if (amount < 255)
                        draw(layer, alpha);
                    draw(layers.at(-1), amount * alpha / 255);
                } else
                    draw(layer, alpha);
            }
        int shade = (100 - global.opacity.at(time)) * 255 / 100;
        if (shade)
            for (auto &px : out.rgba)
                px = over(px, 0xff000000u, u32(shade));
        dirty = false;
    }
};
} // namespace ism
