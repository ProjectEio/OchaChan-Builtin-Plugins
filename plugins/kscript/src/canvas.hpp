#pragma once
#include "player.hpp"

namespace kscript {
struct Canvas {
    static constexpr int w = 800, h = 600;
    using Layers = map<pair<int, int>, Picture>;
    struct Sheet {
        Bitmap source;
        Bitmap current;
        unsigned frame = UINT32_MAX;
        u64 age = 0;
    };
    map<string, Sheet> cache;
    map<unsigned, Bitmap> snapshots;
    vector<u32> output;
    u64 age = 0;
    size_t stored = 0;
    const Bitmap *bitmap(Archive &pack, const string &key, u64 ms) {
        auto it = cache.find(key);
        auto &info = pack.images.at(key);
        if (it == cache.end()) {
            size_t count = size_t(info.w) * info.h * (info.cells + (info.cells > 1));
            while (stored + count > 24u << 20 && !cache.empty()) {
                auto oldest = min_element(cache.begin(), cache.end(), [](auto &a, auto &b) {
                    return a.second.age < b.second.age;
                });
                auto &item = oldest->second;
                stored -= item.source.pixels.size() + item.current.pixels.size();
                cache.erase(oldest);
            }
            Sheet s;
            if (!Art::png(pack.read(key, 20u << 20), s.source) || info.w != unsigned(s.source.w) ||
                info.h * info.cells != unsigned(s.source.h))
                return nullptr;
            if (info.cells > 1) {
                s.current.w = info.w;
                s.current.h = info.h;
                s.current.pixels.resize(info.w * info.h);
            }
            stored += count;
            it = cache.emplace(key, std::move(s)).first;
        }
        auto &s = it->second;
        s.age = ++age;
        if (info.cells <= 1)
            return &s.source;
        unsigned frame = info.cell(ms);
        if (frame != s.frame) {
            s.frame = frame;
            auto n = s.current.pixels.size();
            copy_n(s.source.pixels.begin() + n * frame, n, s.current.pixels.begin());
        }
        return &s.current;
    }
    bool paint(Player &p, const Layers &layers, double ms, vector<u32> &pixels, size_t &budget,
               unsigned level = 0) {
        if (level > 10 || budget < w * h)
            return false;
        budget -= w * h;
        pixels.assign(w * h, 0xff000000u);
        vector<pair<int, int>> order;
        for (auto &[key, layer] : layers) {
            if (!layer.visible || (p.visible.contains(key.first) && !p.visible.at(key.first)))
                continue;
            order.push_back(key);
        }
        auto z = [&](int g) { return p.depth.contains(g) ? p.depth.at(g) : g; };
        stable_sort(order.begin(), order.end(),
                    [&](auto &a, auto &b) { return z(a.first) < z(b.first); });
        for (auto &key : order) {
            auto &l = layers.at(key);
            float a = l.alpha.value(ms);
            if (a <= 0)
                continue;
            u32 tint = (l.color & 0xffffffu) | (u32(a) << 24);
            float x = l.x.value(ms) + l.dx, y = l.y.value(ms) + l.dy;
            auto time = u64(ms) + p.clock - l.time;
            string file = l.file;
            float sx = 1, sy = 1;
            if (!l.clip.empty()) {
                auto &ani = p.game->animations.at(l.clip);
                if (!ani.cycle && time * 60 >= ani.until.back().first * 1000)
                    continue;
                auto &step = ani.sequence[ani.at(time)];
                file = step.image;
                sx = step.sx;
                sy = step.sy;
                if (step.flags == 4)
                    sx = -sx;
            }
            Bitmap single;
            const Bitmap *src = nullptr;
            if (l.fill) {
                single.w = single.h = 1;
                single.pixels = {l.fill};
                src = &single;
            } else if (l.snapshot) {
                if (l.snapshot > p.past.size())
                    return false;
                auto found = snapshots.find(l.snapshot);
                if (found == snapshots.end()) {
                    Bitmap b;
                    b.w = w;
                    b.h = h;
                    if (!paint(p, p.past[l.snapshot - 1], 0, b.pixels, budget, level + 1))
                        return false;
                    if (snapshots.size() > 8)
                        snapshots.erase(snapshots.begin());
                    found = snapshots.emplace(l.snapshot, std::move(b)).first;
                }
                src = &found->second;
            } else if (!file.empty())
                src = bitmap(*p.game, file, time);
            if (!src)
                return false;
            if (l.w.to > 0)
                sx = l.w.value(ms) / src->w;
            if (l.h.to > 0)
                sy = l.h.value(ms) / src->h;
            if (l.flip)
                sx = -sx;
            vector<u32> before;
            if (l.maskMs && ms < l.maskMs)
                before = pixels;
            if (!src->paint(pixels.data(), w, h, x, y, sx, sy, 0, budget, tint))
                return false;
            if (!before.empty()) {
                auto &mask = p.game->masks.at(l.transition);
                auto limit = unsigned(256 * ms / l.maskMs);
                for (int yy = 0; yy < h; ++yy)
                    for (int xx = 0; xx < w; ++xx)
                        if (mask.hit(int(xx * mask.width / w), int(yy * mask.height / h)) >= limit)
                            pixels[yy * w + xx] = before[yy * w + xx];
            }
        }
        return true;
    }
    bool render(Player &p, double ms) {
        size_t budget = 96u << 20;
        return paint(p, p.layers, ms, output, budget);
    }
};
} // namespace kscript
