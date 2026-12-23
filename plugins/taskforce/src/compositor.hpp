#pragma once
#include "player.hpp"
#include "runtime/native_output.hpp"
namespace taskforce {
// The CPU compositor uses the original game canvas. It produces identical
// pixels for the SDK surface and an off-screen regression test.
struct Compositor {
    ocha::runtime::Output output;
    struct Cached {
        Pixels bitmap;
        u64 used = 0;
    };
    map<string, Cached> images;
    map<int, pair<u32, unique_ptr<Movie>>> movies;
    size_t cost = 0;
    u64 frame = 0;
    int width = 0, height = 0, mouseX = 0, mouseY = 0;
    int dx = 0, dy = 0;
    float volume = 0;
    bool good = true;
    const Assets *game = nullptr;
    void clear() {
        output.detach();
        images.clear();
        movies.clear();
        cost = 0;
        game = nullptr;
    }
    bool init(const Assets &data) {
        game = &data;
        width = game->config.width;
        height = game->config.height;
        return output.resize(unsigned(width), unsigned(height));
    }
    const Pixels *picture(const string &key) {
        if (key.empty())
            return nullptr;
        if (auto found = images.find(key); found != images.end()) {
            found->second.used = frame;
            return &found->second.bitmap;
        }
        auto src = game->files.find(key);
        Pixels image;
        if (src == game->files.end() || !image.decode(src->second.read())) {
            good = false;
            return nullptr;
        }
        // Keep the working set bounded. Textures used in the current frame
        // cannot be invalidated while another layer is being resolved.
        while (cost + image.rgba.size() > (24u << 20) && !images.empty()) {
            auto old = min_element(images.begin(), images.end(), [](const auto &a, const auto &b) {
                return a.second.used < b.second.used;
            });
            if (old->second.used == frame) {
                good = false;
                return nullptr;
            }
            cost -= old->second.bitmap.rgba.size();
            images.erase(old);
        }
        cost += image.rgba.size();
        auto it = images.emplace(key, Cached{std::move(image), frame});
        return &it.first->second.bitmap;
    }
    static u32 mix(u32 dst, u32 src, int alpha, int mode = 0) {
        if (alpha <= 0)
            return dst;
        if (!mode && alpha >= 255)
            return 0xff000000 | (src & 0xffffff);
        u32 result = 0xff000000;
        for (unsigned shift = 0; shift <= 16; shift += 8) {
            int c = (src >> shift) & 255, d = (dst >> shift) & 255;
            int v;
            if (mode == 1)
                v = min(255, d + (c * alpha + 127) / 255);
            else if (mode == 2)
                v = max(0, d - (c * alpha + 127) / 255);
            else {
                if (mode == 3)
                    c = (d * c + 127) / 255;
                v = (c * alpha + d * (255 - alpha) + 127) / 255;
            }
            result |= u32(v) << shift;
        }
        return result;
    }
    void rect(int x, int y, int w, int h, u32 color, int alpha = 255) {
        int endX = min(width, x + w), endY = min(height, y + h);
        for (int j = max(y, 0); j < endY; ++j) {
            u32 *row = output.pixels.data() + size_t(width) * j;
            for (int i = max(x, 0); i < endX; ++i)
                row[i] = mix(row[i], color, alpha);
        }
    }
    void blit(const Pixels *src, double x, double y, double sx = 1, double sy = 1, int alpha = 255,
              int mode = 0) {
        if (!src || !alpha || abs(sx) < .0001 || abs(sy) < .0001 || abs(sx) > 256 ||
            abs(sy) > 256 || !isfinite(x) || !isfinite(y) || abs(x) > 1.e8 || abs(y) > 1.e8)
            return;
        double w = src->w * abs(sx), h = src->h * abs(sy);
        int x0 = max(0, int(floor(x))), x1 = min(width, int(ceil(x + w)));
        int y0 = max(0, int(floor(y))), y1 = min(height, int(ceil(y + h)));
        if (x1 <= x0 || y1 <= y0)
            return;
        bool direct = sx == 1 && sy == 1 && trunc(x) == x && trunc(y) == y;
        for (int j = y0; j < y1; ++j) {
            int v = direct ? j - int(y) : clamp(int((j + .5 - y) / abs(sy)), 0, src->h - 1);
            if (sy < 0)
                v = src->h - 1 - v;
            const u32 *row = src->rgba.data() + size_t(v) * src->w;
            u32 *dst = output.pixels.data() + size_t(j) * width;
            for (int i = x0; i < x1; ++i) {
                int u = direct ? i - int(x) : clamp(int((i + .5 - x) / abs(sx)), 0, src->w - 1);
                if (sx < 0)
                    u = src->w - 1 - u;
                auto p = row[u];
                int a = int(p >> 24);
                if (a)
                    dst[i] = mix(dst[i], p, alpha == 255 ? a : (a * alpha + 127) / 255, mode);
            }
        }
    }
    void draw(const string &key, int x, int y, int alpha = 255) {
        blit(picture(key), x, y, 1, 1, alpha);
    }
    const Pixels *video(int slot, const Layer &layer, double now) {
        auto &[generation, movie] = movies[slot];
        if (!movie || generation != layer.generation) {
            auto src = game->files.find(layer.key);
            if (src == game->files.end() || movies.size() > 8)
                return nullptr;
            movie = make_unique<Movie>();
            if (!movie->start(src->second.read()))
                return nullptr;
            generation = layer.generation;
        }
        return movie->sample(layer.movieClock(now), layer.loop) ? &movie->image : nullptr;
    }
    struct Pose {
        Point at, scale;
        int alpha;
    };
    Pose pose(const Presentation &vm, const Layer &layer, int depth = 0) const {
        auto t = layer.clock(vm.time);
        auto move = layer.move.sample(t);
        auto scale = layer.scale.sample(t);
        Point factor{(layer.sx + scale.x) * .01, (layer.sy + scale.y) * .01};
        Point at = Point{double(layer.x), double(layer.y)} + move;
        if (layer.followPointer) {
            at.x += clamp((mouseX - width * .5) / max(1, width) * 20., -10., 10.);
            at.y += clamp((mouseY - height * .5) / max(1, height) * 20., -10., 10.);
        }
        int alpha = clamp(255 + int(layer.alpha.sample(t).x), 0, 255);
        if (depth < 32 && layer.parent >= 0 && vm.layers.contains(layer.parent)) {
            auto parent = pose(vm, vm.layers.at(layer.parent), depth + 1);
            at = {parent.at.x + at.x * parent.scale.x, parent.at.y + at.y * parent.scale.y};
            factor = {clamp(factor.x * parent.scale.x, -32., 32.),
                      clamp(factor.y * parent.scale.y, -32., 32.)};
            alpha = (alpha * parent.alpha + 127) / 255;
        }
        return {at, factor, alpha};
    }
    void paintLayer(const Presentation &vm, int id, const Layer &layer) {
        auto transform = pose(vm, layer);
        auto [at, scale, alpha] = transform;
        if (!alpha)
            return;
        string key = layer.key;
        auto t = layer.clock(vm.time);
        int part = int(layer.frames.sample(t).x);
        if (layer.voicePass >= 0 && volume > .012f) {
            auto &sequence = layer.frames.definitions.at(layer.voicePass);
            if (!sequence.knots.empty()) {
                auto p = min(sequence.knots.size() - 1, size_t(volume * sequence.knots.size() * 3));
                part = int(sequence.knots[p].value.x);
            }
        }
        if (layer.parts.contains(part))
            key = layer.parts.at(part);
        else if (part)
            good = false;
        const auto *img = layer.video ? video(id, layer, vm.time) : picture(key);
        if (layer.video && !img)
            good = false;
        if (img) {
            if (layer.actor)
                at.x += (width - img->w) / 2.;
            at.x += (1. - abs(scale.x)) * img->w * .5;
            at.y += (1. - abs(scale.y)) * img->h * .5;
            blit(img, at.x + dx, at.y + dy, scale.x, scale.y, alpha, layer.blend);
        }
        for (const auto &p : layer.patches)
            blit(picture(p.key), at.x + dx + p.x * scale.x, at.y + dy + p.y * scale.y, scale.x,
                 scale.y, alpha, p.multiply ? 3 : layer.blend);
    }
    void base(const Presentation &vm) {
        if (vm.background.empty())
            return;
        auto bg = picture(vm.background);
        if (!bg)
            return;
        double t = vm.transitionTime
                       ? clamp((vm.time - vm.transitionStart) / vm.transitionTime, 0., 1.)
                       : 1.;
        if (t >= 1 || vm.prior.empty()) {
            blit(bg, dx, dy);
            return;
        }
        blit(picture(vm.prior), dx, dy);
        if (vm.rule.empty()) {
            blit(bg, dx, dy, 1, 1, int(t * 255));
            return;
        }
        auto mask = picture(vm.rule);
        if (!mask)
            return;
        for (int y = 0; y < min(height, bg->h); ++y) {
            for (int x = 0; x < min(width, bg->w); ++x) {
                auto p = mask->rgba[size_t(y * mask->h / height) * mask->w + x * mask->w / width];
                auto &d = output.pixels[size_t(y) * width + x];
                int alpha = clamp(int(t * 287) - int(p & 255), 0, 32) * 255 / 32;
                d = mix(d, bg->rgba[size_t(y) * bg->w + x], alpha);
            }
        }
    }
    void particles(const Presentation &vm) {
        for (auto &[kind, e] : vm.weather) {
            bool rain = kind == "rain" || kind == "storm";
            for (int i = 0; i < e.count; ++i) {
                u32 seed = 2654435761u * u32(i + 71);
                double speed = (rain ? .54 : .042) * (1. + (seed & 15) * .07) * max(1, e.mode);
                auto x = int((seed >> 11) % unsigned(width)) + int(12 * sin(vm.time * .002 + i));
                auto y = int(fmod((seed >> 5) + vm.time * speed, height));
                rect(x, y, 1 + (i % 2), rain ? 12 : 2, 0xfdefff, 100 + (i % 90));
            }
        }
    }
    bool compose(const Presentation &vm) {
        if (!game || output.pixels.empty())
            return false;
        ++frame;
        good = true;
        dx = dy = 0;
        if (vm.shakeTime && vm.time - vm.shakeStart < vm.shakeTime) {
            double phase = (vm.time - vm.shakeStart) / vm.shakePeriod;
            dx = int(vm.shakeX * sin(phase * 2.));
            dy = int(vm.shakeY * cos(phase * 3.));
        }
        erase_if(movies, [&](const auto &p) {
            return !vm.layers.contains(p.first) || !vm.layers.at(p.first).video;
        });
        fill(output.pixels.begin(), output.pixels.end(), 0xff000000);
        base(vm);
        for (auto &[id, l] : vm.layers)
            paintLayer(vm, id, l);
        particles(vm);
        if (vm.red || vm.green || vm.blue) {
            for (auto &p : output.pixels) {
                int r = clamp(int(p & 255) + vm.red, 0, 255);
                int g = clamp(int((p >> 8) & 255) + vm.green, 0, 255);
                int b = clamp(int((p >> 16) & 255) + vm.blue, 0, 255);
                p = 0xff000000 | (u32(b) << 16) | (u32(g) << 8) | u32(r);
            }
        }
        if (vm.fade.duration || vm.fade.color)
            rect(0, 0, width, height, vm.fade.color, int(vm.fade.amount(vm.time) * 255));
        if (vm.flash.duration && vm.time < vm.flash.start + vm.flash.duration)
            rect(0, 0, width, height, vm.flash.color, int(vm.flash.amount(vm.time) * 255));
        return good;
    }
};
} // namespace taskforce
