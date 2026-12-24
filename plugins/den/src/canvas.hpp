#pragma once
#include "player.hpp"

namespace den {
struct Canvas {
    static constexpr int width = 640, height = 480;
    struct Item {
        shared_ptr<Bitmap> image;
        u64 last = 0;
    };
    map<string, Item> cache;
    map<weak_ptr<const View>, shared_ptr<Bitmap>, owner_less<weak_ptr<const View>>> snapshots;
    u64 serial = 0;
    size_t pixels = 0;
    vector<u32> frame;
    shared_ptr<Bitmap> get(Program &g, const Picture &p) {
        auto it = cache.find(p.key);
        if (it != cache.end()) {
            it->second.last = ++serial;
            return it->second.image;
        }
        auto b = make_shared<Bitmap>();
        size_t n = size_t(p.w) * p.h;
        while (!cache.empty() && pixels + n > 16u << 20) {
            auto victim = min_element(cache.begin(), cache.end(), [](auto &a, auto &b) {
                return a.second.last < b.second.last;
            });
            pixels -= victim->second.image->pixels.size();
            cache.erase(victim);
        }
        if (!g.bitmap(p.key, *b) || b->w != p.w || b->h != p.h)
            return {};
        pixels += n;
        cache.emplace(p.key, Item{b, ++serial});
        return b;
    }
    static u32 mix(u32 dst, u32 src, unsigned a, bool add = false) {
        if (!a)
            return dst;
        if (a == 255 && !add)
            return src | 0xff000000;
        u32 out = 0xff000000;
        for (int bit = 0; bit < 24; bit += 8) {
            unsigned f = (src >> bit) & 255, b = (dst >> bit) & 255;
            auto v =
                add ? min(255u, b + (f * a + 127) / 255) : ((f * a + b * (255 - a) + 127) / 255);
            out |= v << bit;
        }
        return out;
    }
    struct Face {
        const Features *data = nullptr;
        Rect src;
        void set(const Features &f, int index) {
            if (f.present && index > 0 && index < 3) {
                data = &f;
                src = f.parts[index];
            }
        }
        bool lookup(int x, int y, int &u, int &v) const {
            if (!data)
                return false;
            x -= data->x;
            y -= data->y;
            if (x < 0 || y < 0 || x >= src.width() || y >= src.height())
                return false;
            u = src.x + x;
            v = src.y + y;
            return true;
        }
    };
    bool draw(const Player &vm, const View &view, int slot, const Layer &l, vector<u32> &dst,
              float elapsed, size_t &budget, const array<bool, 2> &audio, int depth) {
        if (!l.visible)
            return true;
        float t = l.running ? elapsed : 0;
        float opacity = clamp(l.opacity.get(t), 0.f, 1.f);
        if (opacity <= 0)
            return true;
        auto &g = *vm.game;
        auto p = l.picture;
        int age = l.age + int(t);
        if (l.frames)
            p = l.frames->at(min(size_t(age), l.frames->size() - 1));
        Rect body{0, 0, l.w, l.h};
        shared_ptr<Bitmap> bitmap, mask;
        if (p) {
            bitmap = get(g, *p);
            if (!bitmap)
                return false;
            body = p->body;
        } else if (l.still) {
            auto it = snapshots.find(l.still);
            if (it == snapshots.end()) {
                if (snapshots.size() >= 32)
                    return false;
                bitmap = make_shared<Bitmap>();
                bitmap->w = width;
                bitmap->h = height;
                if (!compose(vm, *l.still, bitmap->pixels, 0, budget, {false, false}, depth + 1))
                    return false;
                snapshots.emplace(l.still, bitmap);
            } else
                bitmap = it->second;
        }
        if (l.mask && !(mask = get(g, *l.mask)))
            return false;
        Face eyes, mouth;
        if (p && p->actor) {
            int tick = l.blink >= 0 && age - l.blink < 14 ? age - l.blink : (age + slot * 53) % 217;
            eyes.set(p->eyes, tick < 3 || (tick >= 10 && tick < 13) ? 1 : tick < 10 ? 2 : 0);
            for (int i = 0; i < 2; ++i)
                if (audio[i] && vm.talk[i] == slot) {
                    constexpr int poses[] = {1, 2, 1, 0, 2, 1, 2, 0};
                    mouth.set(p->mouth, poses[(age / 4) % 8]);
                }
        }
        constexpr float rad = 3.14159265359f / 180;
        float x = l.x.get(t) + l.dx.get(t), y = l.y.get(t) + l.dy.get(t);
        float ox = l.ox.get(t), oy = l.oy.get(t);
        float sx = l.sx.get(t) * cos(l.ry.get(t) * rad), sy = l.sy.get(t) * cos(l.rx.get(t) * rad);
        if (abs(sx) < 1e-5f || abs(sy) < 1e-5f)
            return true;
        float angle = l.rz.get(t) * rad;
        if (l.effect) {
            if (l.effect == 13 && l.variant == 2) {
                int id = (age / 2) % 15;
                body = {(id % 8) * 64, (id / 8) * 256, (id % 8 + 1) * 64, (id / 8 + 1) * 256};
            }
            if (!body.inside(bitmap->w, bitmap->h))
                return false;
            ox = body.width() * .5f;
            oy = body.height() * .5f;
            x = 320;
            y = 240;
            if (l.effect == 13 && l.variant == 1) {
                angle += age * .023f;
                sx *= 1.58f;
                sy *= 1.58f;
            } else if (l.effect == 26) {
                x += (l.variant ? 1.f : -1.f) * min(130.f, age * 4.f);
                opacity *= clamp(age / 4.f, 0.f, 1.f);
            } else if (l.effect == 76) {
                sx *= 640.f / body.width();
                sy *= 480.f / body.height();
                opacity *= .65f + .25f * sin(age * .08f);
            }
        }
        float c = cos(angle), s = sin(angle);
        float mx = (body.width() * .5f - ox) * sx, my = (body.height() * .5f - oy) * sy;
        float cx = x + mx * c - my * s, cy = y + mx * s + my * c;
        float dx = (abs(c * sx * body.width()) + abs(s * sy * body.height())) * .5f;
        float dy = (abs(s * sx * body.width()) + abs(c * sy * body.height())) * .5f;
        int x0 = int(clamp(floor(cx - dx), 0.f, 640.f)), x1 = int(clamp(ceil(cx + dx), 0.f, 640.f));
        int y0 = int(clamp(floor(cy - dy), 0.f, 480.f)), y1 = int(clamp(ceil(cy + dy), 0.f, 480.f));
        size_t cost = size_t(x1 - x0) * (y1 - y0);
        if (cost > budget)
            return false;
        budget -= cost;
        bool additive = l.blend || view.blend;
        unsigned a = unsigned(opacity * 255 + .5f);
        for (int j = y0; j < y1; ++j) {
            float u = ox + ((x0 + .5f - x) * c + (j + .5f - y) * s) / sx;
            float v = oy + ((j + .5f - y) * c - (x0 + .5f - x) * s) / sy;
            for (int i = x0; i < x1; ++i, u += c / sx, v -= s / sy) {
                if (u < 0 || v < 0 || u >= body.width() || v >= body.height())
                    continue;
                unsigned alpha = a;
                if (mask) {
                    u32 m = mask->pixels[(j * mask->h / height) * mask->w + i * mask->w / width];
                    unsigned cut = (m & 255u);
                    alpha =
                        unsigned(clamp((opacity * 1.12f - cut / 255.f) * 8.3333f, 0.f, 1.f) * 255);
                } else if (l.erase == 5) {
                    if (j >= height * opacity)
                        continue;
                    alpha = 255;
                }
                u32 src = l.fill;
                if (bitmap) {
                    int qu = int(u) + body.x, qv = int(v) + body.y;
                    if (eyes.data || mouth.data) {
                        if (!eyes.lookup(int(u), int(v), qu, qv))
                            mouth.lookup(int(u), int(v), qu, qv);
                    }
                    src = bitmap->pixels[qv * bitmap->w + qu];
                    alpha = (alpha * (src >> 24) + 127) / 255;
                }
                auto &d = dst[j * width + i];
                d = mix(d, src, alpha, additive);
            }
        }
        return true;
    }

    static void filter(vector<u32> &pixels, const Camera &cam, float t) {
        float x = cam.x.get(t), y = cam.y.get(t), z = cam.z.get(t), time = cam.age + t;
        if (cam.period) {
            float a = time / cam.period;
            x += cam.shakeX * sin(a * 2.41f);
            y += cam.shakeY * sin(a * 1.93f + .6f);
            z += cam.shakeZ * cos(a * 2.77f);
        }
        float warp = cam.distort.get(t);
        float blur = cam.blurType > 0 ? cam.blur.get(t) : 0;
        if (x == 320 && y == 240 && !z && !warp && !blur)
            return;
        auto from = pixels;
        float scale = clamp((600 - z) / 600.f, .05f, 5.f);
        auto sample = [&](float a, float b) {
            if (a < 0 || a >= width || b < 0 || b >= height)
                return 0xff000000u;
            return from[int(b) * width + int(a)];
        };
        for (int j = 0; j < height; ++j) {
            float offset =
                warp * sin((j * cam.frequency * .00001f + time * .125f)) * cam.amplitude * .000125f;
            float sy = y + (j - 240) * scale;
            for (int i = 0; i < width; ++i) {
                float sx = x + offset + (i - 320) * scale;
                u32 v = sample(sx, sy);
                if (blur) {
                    float dx = cam.blurType == 1 ? 1.7f : (cam.centerX - sx) * .012f;
                    float dy = cam.blurType == 1 ? 0 : (cam.centerY - sy) * .012f;
                    if (cam.blurType == 3) {
                        swap(dx, dy);
                        dx = -dx;
                    }
                    u32 a = mix(sample(sx + dx, sy + dy), sample(sx - dx, sy - dy), 128);
                    u32 b = mix(sample(sx + 2 * dx, sy + 2 * dy), sample(sx - 2 * dx, sy - 2 * dy),
                                128);
                    v = mix(v, mix(a, b, 128), unsigned(clamp(blur, 0.f, 1.f) * 204));
                }
                pixels[j * width + i] = v;
            }
        }
    }
    bool compose(const Player &vm, const View &view, vector<u32> &dst, float t, size_t &budget,
                 const array<bool, 2> &audio, int depth) {
        if (depth > 6)
            return false;
        dst.assign(width * height, 0xff000000);
        for (auto &[slot, l] : view.layers)
            if (!draw(vm, view, slot, l, dst, t, budget, audio, depth))
                return false;
        filter(dst, view.camera, t);
        return true;
    }
    bool render(const Player &vm, float ticks, array<bool, 2> audio = {}) {
        if (!vm.game || !isfinite(ticks) || ticks < 0)
            return false;
        erase_if(snapshots, [](auto &item) { return item.first.expired(); });
        size_t budget = 72u << 20;
        return compose(vm, vm.view, frame, min(10000000.f, ticks), budget, audio, 0);
    }
};
} // namespace den
