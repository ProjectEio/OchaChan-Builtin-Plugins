#pragma once
#include "flow.hpp"
namespace caramel {
struct Tween {
    float from = 0, to = 0;
    int time = 0;
    Tween(float value = 0) : from(value), to(value) {}
    float sample(float ms) const {
        return !time || ms >= time ? to : from + (to - from) * (ms / time);
    }
    void set(float v, int ms) {
        if (ms <= 0)
            from = v;
        to = v;
        time = max(0, ms);
    }
    void advance(int ms) {
        from = sample(float(ms));
        time = max(0, time - ms);
    }
};
struct View;
struct Layer {
    const Graphic *image = nullptr;
    const Portrait *actor = nullptr;
    const Animation *anim = nullptr;
    shared_ptr<const View> copy;
    shared_ptr<const Bitmap> frozen;
    int depth = 0;
    Tween x, y, alpha = 1, scale = 1;
    int age = 0, cx = 0, cy = 0;
    bool remove = false;
    string person;
    int duration() const {
        return max({x.time, y.time, alpha.time, scale.time,
                    anim && !anim->loop ? max(0, anim->duration - age) : 0});
    }
    void advance(int ms) {
        for (auto f : {&x, &y, &alpha, &scale})
            f->advance(ms);
        age = min(age + ms, 36000000);
    }
};
struct Cast {
    string name;
    int slot = 0;
};
struct View {
    map<int, Layer, greater<int>> layers;
    map<string, Cast> cast;
    Tween shade, flash;
    u32 color = 0xff000000, flashColor = 0xffffffff;
    int shakeX = 0, shakeY = 0, shakeTime = 0, lastAnim = -1, lastZoom = -1, focus = -1;
    bool grouping = false;
    int remaining() const {
        int duration = max({shade.time, flash.time, shakeTime});
        for (auto &[slot, l] : layers)
            duration = max(duration, l.duration());
        return duration;
    }
    void advance(int ms) {
        shade.advance(ms);
        flash.advance(ms);
        shakeTime = max(0, shakeTime - ms);
        for (auto it = layers.begin(); it != layers.end();) {
            auto &layer = it->second;
            layer.advance(ms);
            if (layer.remove && !layer.alpha.time)
                it = layers.erase(it);
            else
                ++it;
        }
    }
    bool capture(Program &g, int slot);
    void hide(const string &who, int transition, int ms) {
        for (auto it = layers.begin(); it != layers.end();) {
            auto &l = it->second;
            if (l.person.empty() || (!who.empty() && l.person != who)) {
                ++it;
                continue;
            }
            if (ms <= 0)
                it = layers.erase(it);
            else {
                l.alpha.set(0, ms);
                l.remove = true;
                if (transition == 2)
                    l.x.set(l.x.to + (l.x.to < 400 ? -80 : 80), ms);
                ++it;
            }
        }
    }
    bool actor(Program &g, const Instruction &in) {
        auto name = in.names[0];
        if (name.size() < 3 || name.size() > 32)
            return false;
        auto key = name.substr(0, 3);
        auto previous = cast.find(key);
        if (name.size() == 3) {
            if (previous == cast.end())
                return false;
            name = previous->second.name;
        } else if (name.size() == 5 && !g.files.contains(name + ".png")) {
            // An expression-only name inherits the current costume and pose.
            if (previous == cast.end() || previous->second.name.size() <= 5)
                return false;
            name += previous->second.name.substr(5);
        }
        int slot = in.arg[1], transition = in.arg[2], ms = in.arg[3];
        if (slot == -1) {
            // -1 retains the actor’s position. A newly declared actor starts in the centre.
            slot = previous == cast.end() ? Cast{}.slot : previous->second.slot;
        }
        if (slot < 0 || slot > 6 || transition < 0 || transition > 2 || ms < -1)
            return false;
        auto portrait = g.portrait(name);
        if (!portrait)
            return false;
        static constexpr int centers[7] = {400, 200, 600, 100, 300, 500, 700};
        // The seven standing positions occupy layers 10..16 around slot 13.
        auto id = 10 + centers[slot] / 100 - 1;
        Layer l;
        bool same = layers.contains(id) && layers.at(id).person == key;
        if (same)
            l = layers.at(id);
        hide(key, 0, 0);
        l.actor = portrait;
        l.person = key;
        l.age = 0;
        l.remove = false;
        auto target = float(centers[slot] - portrait->body->w / 2);
        if (!same || ms >= 0) {
            l.y = 0;
            l.x = target;
            l.alpha = 1;
            if (ms > 0) {
                l.alpha = 0;
                l.alpha.set(1, ms);
                if (transition == 2) {
                    l.x = target + (centers[slot] < 400 ? -80 : 80);
                    l.x.set(target, ms);
                }
            }
        }
        cast[key] = {name, slot};
        layers[id] = std::move(l);
        return true;
    }
    static u32 tint(const array<int, 6> &a) {
        return 0xff000000u | u32(a[1]) | u32(a[2]) << 8 | u32(a[3]) << 16;
    }
    bool command(Program &g, const Instruction &in, int &delay) {
        auto &a = in.arg;
        auto &name = in.names[0];
        int id = a[0], x = a[1], y = a[2];
        auto valid = [](int i) { return i >= 0 && i <= 63; };
        switch (in.op) {
        case Op::Transition:
            if (!valid(id) || !capture(g, id))
                return false;
            return true;
        case Op::Screen:
            if (!valid(id) || x != -1 || y != -1 || a[3] != -1)
                return false;
            if (layers.contains(id)) {
                layers[id].x = 0;
                layers[id].y = 0;
                layers[id].alpha = 1;
                layers[id].scale = 1;
            }
            return true;
        case Op::FadeOut:
            color = tint(a);
            shade.set(1, a[4]);
            delay = a[4];
            return true;
        case Op::FadeIn:
            if (x < 0)
                return false;
            shade.set(0, x);
            delay = x;
            return true;
        case Op::Flash:
            flashColor = tint(a);
            flash = 1;
            flash.set(0, a[4]);
            return true;
        case Op::Background:
        case Op::Event: {
            if (y < 0)
                return false;
            auto img = g.image(name);
            if (!img)
                return false;
            if (y && layers.contains(20)) {
                auto old = layers.at(20);
                old.alpha.set(0, y);
                old.remove = true;
                layers[19] = std::move(old);
            }
            auto &bg = layers[20];
            bg = {};
            bg.image = img;
            bg.x = float((800 - img->w) / 2);
            bg.y = float((600 - img->h) / 2);
            if (in.op == Op::Event)
                hide({}, 0, 0);
            return true;
        }
        case Op::ClearBackground:
            if (x < 0)
                return false;
            if (layers.contains(20)) {
                auto &l = layers.at(20);
                if (!x)
                    layers.erase(20);
                else {
                    l.alpha.set(0, x);
                    l.remove = true;
                }
            }
            return true;
        case Op::Show:
            if (x < 0)
                return false;
            for (auto &[slot, l] : layers)
                if (l.actor && !l.remove) {
                    l.alpha = 0;
                    l.alpha.set(1, x);
                }
            return true;
        case Op::Actor:
            return actor(g, in);
        case Op::Remove:
            if (y < 0 || x < 0 || x > 2)
                return false;
            hide(name, x, y);
            return true;
        case Op::Arrange:
            if (x < 0 || id < 0 || id > 2)
                return false;
            for (auto &s : in.names)
                if (!s.empty())
                    hide(s, id, x);
            return true;
        case Op::Focus:
            if (id < 0 || id > 6)
                return false;
            focus = id;
            return true;
        case Op::Shake:
            if (id < 0 || x < 0)
                return false;
            shakeX = id;
            shakeY = x;
            shakeTime = 350;
            return true;
        case Op::Free:
            if (!valid(id))
                return false;
            layers.erase(id);
            return true;
        case Op::Image:
        case Op::Animate: {
            if (!valid(id))
                return false;
            auto &l = layers[id];
            Tween opacity = l.alpha;
            l = {};
            l.alpha = opacity;
            if (in.op == Op::Image) {
                if (!(l.image = g.image(name)))
                    return false;
            } else {
                if (!(l.anim = g.animation(name)))
                    return false;
                l.image = l.anim->frames.front().graphic;
                lastAnim = id;
            }
            l.x = float(y == -1 ? (800 - l.image->w) / 2 : y);
            l.y = float(a[3] == -1 ? (600 - l.image->h) / 2 : a[3]);
            return true;
        }
        case Op::Alpha:
            if (!valid(id) || x < 0 || x > 100 || y < -1 || y > 3600000)
                return false;
            layers[id].alpha.set(x * .01f, y);
            return true;
        case Op::Move: {
            if (!valid(id) || a[3] < 0 || a[3] > 3600000 || (a[5] != -1 && a[5] != 1))
                return false;
            auto &l = layers[id];
            l.x.set(l.x.from + x, a[3]);
            l.y.set(l.y.from + y, a[3]);
            return true;
        }
        case Op::BeginMotion:
            if (grouping)
                return false;
            grouping = true;
            return true;
        case Op::EndMotion:
            if (!grouping)
                return false;
            grouping = false;
            return true;
        case Op::WaitMotion:
            for (auto &[k, l] : layers)
                delay = max({delay, l.x.time, l.y.time, l.alpha.time});
            return true;
        case Op::WaitAlpha:
            for (auto &[k, l] : layers)
                delay = max(delay, l.alpha.time);
            return true;
        case Op::WaitAnimation:
            if (!layers.contains(lastAnim) || !layers.at(lastAnim).anim)
                return false;
            delay = max(0, layers.at(lastAnim).anim->duration - layers.at(lastAnim).age);
            return true;
        case Op::Pan:
            if (!valid(id))
                return false;
            layers[id].cx = x;
            layers[id].cy = y;
            return true;
        case Op::Zoom:
            if (!valid(id) || x <= 0 || x > 6400 || a[4] < 0)
                return false;
            layers[id].scale.set(x * .01f, a[4]);
            lastZoom = id;
            return true;
        case Op::WaitZoom:
            if (!layers.contains(lastZoom))
                return false;
            delay = layers.at(lastZoom).scale.time;
            return true;
        default:
            return false;
        }
    }
};
struct Compositor {
    static constexpr int W = 800, H = 600, maxDepth = 3;
    struct Item {
        shared_ptr<Bitmap> pixels;
        u64 recent;
        bool opaque;
    };
    map<const Graphic *, Item> cache;
    map<weak_ptr<const View>, shared_ptr<Bitmap>, owner_less<weak_ptr<const View>>> captures;
    u64 clock = 0;
    size_t used = 0;
    const Item *image(const Program &g, const Graphic &pic) {
        if (auto found = cache.find(&pic); found != cache.end()) {
            found->second.recent = ++clock;
            return &found->second;
        }
        size_t pixels = size_t(pic.w) * pic.h;
        while (!cache.empty() && used + pixels > 20u << 20) {
            auto old = min_element(cache.begin(), cache.end(), [](auto &a, auto &b) {
                return a.second.recent < b.second.recent;
            });
            used -= old->second.pixels->pixels.size();
            cache.erase(old);
        }
        auto b = make_shared<Bitmap>();
        if (!g.bitmap(pic.key, *b) || pic.w != b->w || pic.h != b->h)
            return nullptr;
        bool solid =
            all_of(b->pixels.begin(), b->pixels.end(), [](u32 px) { return (px >> 24) == 255; });
        used += pixels;
        return &cache.emplace(&pic, Item{b, ++clock, solid}).first->second;
    }
    static u32 blend(u32 a, u32 b, unsigned alpha) {
        if (alpha >= 255)
            return b | 0xff000000;
        if (!alpha)
            return a;
        u32 result = 0xff000000;
        for (int shift = 0; shift < 24; shift += 8) {
            auto x = (a >> shift) & 255, y = (b >> shift) & 255;
            result |= ((x * (255 - alpha) + y * alpha + 127) / 255) << shift;
        }
        return result;
    }
    static void wash(vector<u32> &dst, u32 color, float factor) {
        if (factor <= 0)
            return;
        if (factor >= 1) {
            fill(dst.begin(), dst.end(), color);
            return;
        }
        unsigned a = unsigned(factor * 255 + .5f);
        for (auto &c : dst)
            c = blend(c, color, a);
    }
    bool compose(const Program &g, const View &v, vector<u32> &target, float time, size_t &budget,
                 int depth) {
        if (depth > maxDepth)
            return false;
        target.assign(W * H, 0xff000000);
        float dx = 0, dy = 0;
        if (v.shakeTime > time) {
            dx = sin((350 - v.shakeTime + time) * .11f) * v.shakeX;
            dy = cos((350 - v.shakeTime + time) * .079f) * v.shakeY;
        }
        for (auto &[id, l] : v.layers) {
            float opacity = clamp(l.alpha.sample(time), 0.f, 1.f);
            if (opacity <= 0)
                continue;
            float scale = l.scale.sample(time);
            auto x = l.x.sample(time) + dx + l.cx * (1 - scale),
                 y = l.y.sample(time) + dy + l.cy * (1 - scale);
            u32 tint = (u32(opacity * 255 + .5f) << 24) | 0xffffff;
            auto paint = [&](const Graphic &graphic, float left, float top) {
                auto item = image(g, graphic);
                if (!item)
                    return false;
                auto &b = *item->pixels;
                if (left == 0 && top == 0 && item->opaque && b.w == W && b.h == H && scale == 1 &&
                    tint == 0xffffffff) {
                    if (budget < W * H)
                        return false;
                    budget -= W * H;
                    target = b.pixels;
                    return true;
                }
                return b.paint(target.data(), W, H, left + b.w * scale * .5, top + b.h * scale * .5,
                               scale, scale, 0, budget, tint);
            };
            auto frozen = l.frozen;
            if (l.copy) {
                auto it = captures.find(l.copy);
                if (it == captures.end()) {
                    if (captures.size() >= 32)
                        return false;
                    auto body = make_shared<Bitmap>();
                    body->w = W;
                    body->h = H;
                    if (!compose(g, *l.copy, body->pixels, 0, budget, depth + 1))
                        return false;
                    it = captures.emplace(l.copy, std::move(body)).first;
                }
                frozen = it->second;
            }
            if (frozen) {
                if (!frozen->paint(target.data(), W, H, x + W * .5 * scale, y + H * .5 * scale,
                                   scale, scale, 0, budget, tint))
                    return false;
            } else if (l.actor) {
                if (!paint(*l.actor->body, x, y))
                    return false;
                if (l.actor->face &&
                    !paint(*l.actor->face, x + l.actor->x * scale, y + l.actor->y * scale))
                    return false;
            } else if (l.anim) {
                auto &f = l.anim->sample(l.age + int(time));
                if (!paint(*f.graphic, x + f.x, y + f.y))
                    return false;
            } else if (l.image && !paint(*l.image, x, y))
                return false;
        }
        wash(target, v.color, v.shade.sample(time));
        wash(target, v.flashColor, v.flash.sample(time));
        return true;
    }
};
inline bool View::capture(Program &g, int slot) {
    // Capture the visible layers at this exact instant. Screen effects are
    // applied once, on top of the final picture.
    auto previous = make_shared<View>();
    int depth = 0;
    for (auto &[id, l] : layers) {
        if (l.alpha.from <= 0)
            continue;
        // A full, untransformed screen copy obscures everything behind it.
        if ((l.copy || l.frozen) && l.alpha.from == 1 && l.x.from == 0 && l.y.from == 0 &&
            l.scale.from == 1) {
            previous->layers.clear();
            depth = 0;
        }
        previous->layers.emplace(id, l);
        depth = max(depth, l.depth);
    }
    Layer item;
    if (depth >= Compositor::maxDepth) {
        // Fast input can issue another transition before the previous one
        // finishes. Flatten the existing composition instead of truncating it.
        Compositor renderer;
        auto b = make_shared<Bitmap>();
        b->w = renderer.W;
        b->h = renderer.H;
        size_t budget = 64u << 20;
        if (!renderer.compose(g, *previous, b->pixels, 0, budget, 0))
            return false;
        item.frozen = std::move(b);
    } else {
        item.depth = depth + 1;
        item.copy = std::move(previous);
    }
    layers[slot] = std::move(item);
    return true;
}
} // namespace caramel
