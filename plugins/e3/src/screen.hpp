#pragma once
#include "player.hpp"
namespace e3 {
struct View {
    float scale, x, y;
    explicit View(const Player &p)
        : scale(min(1280 / p.width, 720 / p.height)), x((1280 - p.width * scale) / 2),
          y((720 - p.height * scale) / 2) {}
};
struct Canvas {
    using Bitmap = Archive::Bitmap;
    struct Item {
        Bitmap bitmap;
        u64 last = 0;
    };
    map<string, Item> cache;
    size_t pixels = 0;
    vector<u32> frame, prior;
    u64 stamp = 0;
    const Bitmap *picture(Program &game, const string &key) {
        if (auto it = cache.find(key); it != cache.end()) {
            it->second.last = ++stamp;
            return &it->second.bitmap;
        }
        auto d = game.dimensions.find(key);
        if (d == game.dimensions.end())
            return nullptr;
        size_t count = size_t(d->second.first) * d->second.second;
        while (!cache.empty() && pixels + count > 24u << 20) {
            auto old = min_element(cache.begin(), cache.end(),
                                   [](auto &a, auto &b) { return a.second.last < b.second.last; });
            pixels -= old->second.bitmap.pixels.size();
            cache.erase(old);
        }
        Bitmap b;
        if (!Archive::bitmap(game.read(key, 16u << 20), b) || u32(b.w) != d->second.first ||
            u32(b.h) != d->second.second)
            return nullptr;
        pixels += count;
        return &cache.emplace(key, Item{std::move(b), ++stamp}).first->second.bitmap;
    }
    static bool visible(int x, int y, int w, int h, int strips, int dir, float fraction) {
        if (fraction <= 0)
            return false;
        if (fraction >= 1)
            return true;
        bool vertical = dir < 2;
        int n = vertical ? w : h;
        int pos = vertical ? x : y;
        if (dir & 1)
            pos = n - 1 - pos;
        return float((pos * strips) % n) < fraction * n;
    }
    bool render(const Player &vm, double elapsed, bool hide) {
        int width = int(vm.width), height = int(vm.height);
        auto size = size_t(width) * height;
        frame.assign(size, 0xff000000);
        float ticks = float(elapsed * .06);
        size_t budget = 64u << 20;
        for (auto &name : vm.order) {
            auto &l = vm.layers.at(name);
            if (l.bus >= 0 || l.shown.empty())
                continue;
            if (l.kind == Op::TextLayer && (!vm.interfaceOn || hide))
                continue;
            auto pose = l.at(ticks);
            if (pose.a.value <= 0 || !pose.w.value || !pose.h.value)
                continue;
            auto b = picture(*vm.game, l.shown);
            if (!b)
                return false;
            auto sx = pose.w.value, sy = pose.h.value;
            auto x = pose.x.value + b->w * sx * .5f * (1 - pose.alignX);
            auto y = pose.y.value + b->h * sy * .5f * (1 - pose.alignY);
            bool blind = l.strips && l.move && l.move->length && ticks < l.move->length;
            if (blind)
                prior = frame;
            if (!b->paint(frame.data(), width, height, x, y, sx, sy, 0, budget, pose.tint()))
                return false;
            if (blind) {
                if (budget < size)
                    return false;
                budget -= size;
                for (int y = 0; y < height; y++)
                    for (int x = 0; x < width; x++) {
                        size_t at = size_t(y) * width + x;
                        if (!visible(x, y, width, height, l.strips, l.direction,
                                     ticks / l.move->length))
                            frame[at] = prior[at];
                    }
            }
        }
        return true;
    }
};
inline size_t prefix(const string &line, size_t glyphs) {
    size_t i = 0;
    while (i < line.size() && glyphs--) {
        do {
            ++i;
        } while (i < line.size() && (u8(line[i]) & 0xc0) == 0x80);
    }
    return i;
}
} // namespace e3
