#pragma once
#include "pages.hpp"
#include <bit>

namespace ocha::majiro {
// Majiro's transparency, position and transform clocks run concurrently.
// A negative final interval terminates a sequence without looping.
struct Curve {
    struct Point {
        float value;
        int end;
    };
    vector<Point> points;
    int ease = 0, origin = 0;
    bool repeat = false;
    float sample(float from, int time) const {
        int start = origin;
        if (time < start)
            return from;
        if (repeat && duration() > origin)
            time = origin + (time - origin) % (duration() - origin);
        for (auto point : points) {
            if (time < point.end) {
                float p = float(time - start) / (point.end - start);
                if (ease == 1)
                    p = 1.f - cosf(p * 1.570796327f);
                if (ease == 2)
                    p = sinf(p * 1.570796327f);
                return from + (point.value - from) * p;
            }
            start = point.end;
            from = point.value;
        }
        return from;
    }
    int duration() const { return points.empty() ? 0 : points.back().end; }
};

struct SpriteState {
    // New sprites are parked off-screen until their first placement.
    static constexpr int parking = 100000;
    static constexpr int coordinateLimit = 1 << 22;
    enum Property { X, Y, Transparency, ScaleX, ScaleY, Rotation, Count };
    Sprite image;
    int page = 0;
    bool release = false;
    Box clip;
    struct Cell {
        int index, end;
    };
    vector<Cell> frames;
    bool loop = false;
    int began = 0;
    Box sampleCell(int now, int width) const {
        auto result = clip;
        if (frames.empty())
            return result;
        int t = max(0, now - began);
        if (loop && frames.back().end)
            t %= frames.back().end;
        int index = frames.back().index;
        for (auto c : frames)
            if (t < c.end) {
                index = c.index;
                break;
            }
        if (index >= 0) {
            int cols = max(1, width / clip.w);
            result.x += index % cols * clip.w;
            result.y += index / cols * clip.h;
        }
        return result;
    }
    array<Curve, Count> curves;
    array<float, Count> base{0, 0, 0, 1, 1, 0};
    int visibility = 0;
    bool transformed = false;
    float value(Property prop, int time) const { return curves[prop].sample(base[prop], time); }
    void set(Property prop, float target, int end, int now, int ease = 0) {
        base[prop] = value(prop, now);
        curves[prop] = {{{target, now + end}}, ease, now};
    }
    int activeUntil() const {
        int end = 0;
        if (frames.size() > 1) {
            if (loop)
                return INT32_MAX;
            end = began + frames.back().end;
        }
        for (auto &c : curves) {
            if (c.repeat)
                return INT32_MAX;
            end = max(end, c.duration());
        }
        return end;
    }
    Sprite at(int time) const {
        auto sp = image;
        sp.x = truncf(value(X, time));
        sp.y = truncf(value(Y, time));
        sp.alpha = 1.f - floorf(value(Transparency, time)) / 255.f;
        sp.scaleX = value(ScaleX, time);
        sp.scaleY = value(ScaleY, time);
        sp.rotation = value(Rotation, time);
        sp.hidden = visibility != 0 || sp.scaleX == 0 || sp.scaleY == 0;
        if (sp.scaleX < 0) {
            sp.scaleX = -sp.scaleX;
            sp.flip = true;
        }
        if (sp.scaleY < 0) {
            sp.scaleY = -sp.scaleY;
            sp.flipY = true;
        }
        if (transformed)
            sp.anchorX = sp.anchorY = .5f;
        return sp;
    }
};

struct Sprites {
    using S = SpriteState;
    Pages pages;
    array<SpriteState, size_t(Plane::Count)> planes{};
    map<int, S> live;
    vector<int> order;
    int serial = 0, pasted = 0, now = 0;
    // Rebuild the scene after mutations. Short waits and cooperative yields
    // in static scenes otherwise resampled every sprite many times per frame.
    int activeUntil = 0;
    u64 renderedRevision = 0;
    bool dirty = true;
    int remaining() const {
        if (!dirty)
            return clamp(activeUntil - now, 0, 600000);
        int end = now;
        for (auto &s : planes)
            end = max(end, s.activeUntil());
        for (auto &[id, s] : live)
            end = max(end, s.activeUntil());
        return min(600000, end - now);
    }
    void update(Picture &scene, int delta = 0) {
        int before = now;
        now += min(clamp(delta, 0, 600000), INT32_MAX - now);
        bool rebuild = dirty || renderedRevision != pages.revision;
        if (!rebuild && (now == before || before >= activeUntil))
            return;
        activeUntil = 0;
        for (size_t i = 0; i < planes.size(); ++i) {
            int end = planes[i].activeUntil();
            activeUntil = max(activeUntil, end);
            if (rebuild || end > before)
                scene.planes[i] = planes[i].at(now);
        }
        int priority = 0;
        for (int id : order) {
            auto &state = live.at(id);
            ++priority;
            int end = state.activeUntil();
            activeUntil = max(activeUntil, end);
            if (!rebuild && end <= before)
                continue;
            auto sp = state.at(now);
            sp.z = priority;
            auto src = pages.get(state.page);
            if (src)
                scene.tiles[id] = {src, state.sampleCell(now, src->w)};
            else
                scene.tiles.erase(id);
            scene.sprites[id] = std::move(sp);
        }
        dirty = false;
        renderedRevision = pages.revision;
    }
    void background(Picture &scene, const string &key) {
        scene.setBackground(key);
        pasted = 0;
        dirty = true;
        update(scene);
    }
    template <class Values, class Result>
    bool run(u32 id, const Values &args, const string &key, const Archive &arc, Picture &scene,
             Result &ret, int &delay, bool &failed) {
        const auto n = args.size();
        int slot = n ? args.front().i : 0;
        bool system = slot >= handle(Plane::Background) && slot < handle(Plane::Count);
        auto invalid = [&] {
            failed = true;
            return true;
        };
        switch (id) {
        case 0xc2c3c4f4: // sprite_create_file
        case 0xcd71fe7a:
        case 0xef4581dc: // sprite_create(page, [srcX,srcY,w,h,dest])
        case 0xf6a05538: {
            if ((n != 1 && n != 5 && n != 6) || (n == 6 && args[5].i != 0) || live.size() >= 128 ||
                serial >= 1000000)
                return invalid();
            bool own = id == 0xc2c3c4f4 || id == 0xcd71fe7a;
            int page = own ? pages.open(arc, key, true) : slot;
            auto src = pages.get(page);
            if (!src)
                return invalid();
            Box crop = n == 1 ? Box{0, 0, src->w, src->h}
                              : Box{args[1].i, args[2].i, args[3].i, args[4].i};
            if (!crop.valid() || crop.x < 0 || crop.y < 0 || crop.x + crop.w > src->w ||
                crop.y + crop.h > src->h)
                return invalid();
            auto &s = live[++serial];
            s.page = page;
            s.release = own;
            s.clip = crop;
            s.image.file = src->file;
            s.base[S::X] = s.base[S::Y] = S::parking;
            s.transformed = id == 0xcd71fe7a || id == 0xf6a05538;
            dirty = true;
            order.push_back(serial);
            ret = serial;
            return true;
        }
        case 0xdcc706ef:
            if (n != 1)
                return invalid();
            ret = int(system || live.contains(slot));
            return true;
        case 0x721fa5b7:
        case 0x63c341b1:
            if (n > 1 || (n && !live.contains(slot)))
                return invalid();
            dirty = true;
            for (auto &[i, s] : live)
                if (!n || slot == i)
                    s.visibility += id == 0x721fa5b7 ? -1 : 1;
            return true;
        case 0x58b31737: // sprite_release
            if (n != 1 || !live.contains(slot))
                return invalid();
            dirty = true;
            if (live.at(slot).release)
                pages.live.erase(live.at(slot).page);
            live.erase(slot);
            erase(order, slot);
            scene.remove(slot);

            return true;
        case 0x8838fd56: // sprite_page_auto_release
        case 0x265e07d7:
        case 0x63f660a2:
        case 0xfef981d4:
        case 0x7b0e970d:
        case 0x52819912:
        case 0xc29b30e3:
        case 0xdfdba8e4:
        case 0x103edac0:
        case 0xe119d5ba:
        case 0x40258a56:
        case 0xff7c52e6:
        case 0xf80bc9b6:
        case 0xa30a7d75:
        case 0xd7771b72:
        case 0x3b1d5537:
        case 0xba383010:
        case 0x01b4517c:
        case 0x6f384a3d:
        case 0x661afb43:
        case 0x4ab0caef:
        case 0x6b4a7873:
        case 0xf6459905:
        case 0x68ef2987:
        case 0xe76f8a65:
        case 0x42e41a6b:
        case 0x4a02d664:
        case 0x5548ef5e:
        case 0x69073588:
        case 0x7bffc5b1:
            break;
        default:
            return false;
        }
        auto it = live.find(slot);
        if (!system && it == live.end()) {
            if (id == 0x68ef2987 && n == 1) {
                ret = 0;
                return true;
            }
            return invalid();
        }
        auto &s = system ? planes[slot - handle(Plane::Background)] : it->second;
        if (system && id != 0x4ab0caef && id != 0xe119d5ba && id != 0x6b4a7873 &&
            id != 0xf6459905 && id != 0x68ef2987 && id != 0x40258a56 && id != 0xff7c52e6 &&
            id != 0xf80bc9b6 && id != 0xd7771b72)
            return invalid();
        switch (id) {
        case 0x265e07d7:
        case 0x63f660a2:
        case 0x6b4a7873:
        case 0xf6459905:
        case 0x68ef2987:
        case 0xe76f8a65:
        case 0x42e41a6b:
        case 0xd7771b72:
        case 0xf80bc9b6:
            break;
        default:
            dirty = true;
        }
        switch (id) {
        case 0x8838fd56:
            if (n > 2)
                return invalid();
            s.release = n == 1 || args[1].i != 0;
            break;
        case 0x265e07d7:
        case 0x63f660a2:
        case 0xfef981d4:
            if (n != 1)
                return invalid();
            ret = id == 0x265e07d7 ? s.page : id == 0x63f660a2 ? s.clip.w : s.clip.h;
            break;
        case 0x7b0e970d: {
            if (n != 5)
                return invalid();
            auto src = pages.get(s.page);
            Box bounds{args[1].i, args[2].i, args[3].i, args[4].i};
            if (!src || !bounds.valid() || bounds.x < 0 || bounds.y < 0 ||
                bounds.x + bounds.w > src->w || bounds.y + bounds.h > src->h)
                return invalid();
            s.clip = bounds;
            s.frames.clear();
            s.loop = false;
            break;
        }
        case 0x52819912:
        case 0xc29b30e3:
        case 0xdfdba8e4: {
            auto src = pages.get(s.page);
            if (!src || n > 129 || now > INT32_MAX - 600000)
                return invalid();
            if (id != 0xdfdba8e4 || s.frames.empty() || n == 1) {
                s.frames.clear();
                s.began = now;
                s.loop = false;
            }
            int total = s.frames.empty() ? 0 : s.frames.back().end;
            for (size_t j = 1; j < n; j += 2) {
                int k = args[j].i, ms = j + 1 < n ? args[j + 1].i : -1;
                if (k != -2) {
                    int cols = src->w / s.clip.w;
                    if (k < 0 || k >= cols * (src->h / s.clip.h) ||
                        (k % cols + 1) * s.clip.w + s.clip.x > src->w ||
                        (k / cols + 1) * s.clip.h + s.clip.y > src->h)
                        return invalid();
                }
                if (ms < -1 || ms > 600000 || s.frames.size() >= 64 || (ms < 0 && j + 2 < n))
                    return invalid();
                if (ms >= 0) {
                    if (id == 0x52819912 && ms < total)
                        return invalid();
                    total = id == 0x52819912 ? ms : total + ms;
                    if (total > 600000)
                        return invalid();
                }
                s.frames.push_back({k, total});
                s.loop = ms >= 0 && total > 0;
            }
            break;
        }
        case 0x103edac0:
            if (n != 1 || s.loop)
                return invalid();
            if (!s.frames.empty())
                delay = max(0, s.began + s.frames.back().end - now);
            break;
        case 0xe119d5ba: { // position and axis-specific easing bits
            if (n != 3 && n != 4)
                return invalid();
            auto flags = n == 4 ? u32(args[3].i) : 0;
            int duration = flags & 0xffffff;
            if (duration > 600000 || now > INT32_MAX - duration ||
                abs(double(args[1].i)) > S::coordinateLimit ||
                abs(double(args[2].i)) > S::coordinateLimit)
                return invalid();
            s.set(S::X, float(args[1].i), duration, now,
                  flags & 0x40000000   ? 1
                  : flags & 0x20000000 ? 2
                                       : 0);
            s.set(S::Y, float(args[2].i), duration, now,
                  flags & 0x10000000   ? 1
                  : flags & 0x08000000 ? 2
                                       : 0);
            break;
        }
        case 0x6b4a7873:
        case 0xf6459905:
            if (n != 1)
                return invalid();
            ret = int(s.value(id == 0x6b4a7873 ? S::X : S::Y, now));
            break;
        case 0xe76f8a65:
        case 0x42e41a6b:
            if (n != 1)
                return invalid();
            ret = Result::real(s.value(id == 0xe76f8a65 ? S::ScaleX : S::ScaleY, now));
            break;
        case 0x68ef2987:
        case 0x40258a56:
        case 0xd7771b72: {
            if (n != 1)
                return invalid();
            int end = id == 0xd7771b72 ? s.curves[S::Transparency].duration()
                                       : max(s.curves[S::X].duration(), s.curves[S::Y].duration());
            if (id == 0x68ef2987)
                ret = int(end > now);
            else
                delay = max(0, end - now);
            break;
        }
        case 0x4ab0caef: { // paste the current sample into the destination canvas
            if (n != 2 && n != 4)
                return invalid();
            int destination = args[1].i;
            auto sp = s.at(now);
            if (n == 4) {
                sp.x = float(args[2].i);
                sp.y = float(args[3].i);
            }
            if (sp.hidden || sp.alpha <= 0)
                break;
            Slice part;
            if (system) {
                if (slot != handle(Plane::Background))
                    return invalid();
                if (scene.background.empty())
                    break;
                int tmp = pages.open(arc, scene.background, true);
                if (!tmp)
                    return invalid();
                auto src = pages.get(tmp);
                pages.live.erase(tmp);
                sp.file = src->file;
                part = {src, {0, 0, src->w, src->h}};
            } else {
                auto src = pages.get(s.page);
                if (!src)
                    return invalid();
                part = {src, s.sampleCell(now, src->w)};
            }
            if (destination && destination != Pages::front) {
                auto dest = pages.get(destination);
                if (!dest)
                    return invalid();
                const float extent = abs(sp.scaleX) * part.clip.w + abs(sp.scaleY) * part.clip.h;
                if (sp.x + extent <= 0 || sp.y + extent <= 0 || sp.x - extent >= dest->w ||
                    sp.y - extent >= dest->h)
                    return true;
                if (abs(sp.x) > 65536 || abs(sp.y) > 65536)
                    return invalid();
                int w = int(lroundf(sp.scaleX * part.clip.w)),
                    h = int(lroundf(sp.scaleY * part.clip.h));
                Box to{int(sp.x - w * max(sp.anchorX, 0.f)), int(sp.y - h * max(sp.anchorY, 0.f)),
                       w, h};
                if (!pages.write(scene, destination,
                                 {part, to, 0, false, sp.alpha, sp.rotation, sp.flip, sp.flipY,
                                  part.source->blend}))
                    return invalid();
            } else {
                if (pasted >= 64)
                    return invalid();
                sp.z = -64 + pasted;
                ++pasted;
                scene.tiles[-pasted] = std::move(part);
                scene.sprites[-pasted] = std::move(sp);
            }
            break;
        }
        case 0x4a02d664:
        case 0x5548ef5e:
        case 0x69073588:
        case 0x7bffc5b1: {
            if (n != 1 && n != 2)
                return invalid();
            int reference = n == 2 ? args[1].i : 0;
            bool systemTarget =
                reference >= handle(Plane::Background) && reference < handle(Plane::Count);
            if (reference && !systemTarget && !live.contains(reference))
                return invalid();
            if (reference == slot)
                break;
            bool high = id == 0x4a02d664 || id == 0x5548ef5e;
            erase(order, slot);
            // The primary picture is below script layers. Console and face
            // are painted over the picture group.
            auto pos = systemTarget
                           ? (reference == handle(Plane::Background) ? order.begin() : order.end())
                       : reference ? find(order.begin(), order.end(), reference)
                       : high      ? order.end()
                                   : order.begin();
            if (high && reference && !systemTarget)
                ++pos;
            order.insert(pos, slot);
            break;
        }
        default: {
            bool series =
                id == 0xf80bc9b6 || id == 0xa30a7d75 || id == 0x01b4517c || id == 0x6f384a3d;
            auto prop = (id == 0xff7c52e6 || id == 0xf80bc9b6 || id == 0xa30a7d75) ? S::Transparency
                        : (id == 0x3b1d5537 || id == 0x01b4517c)                   ? S::ScaleX
                        : (id == 0xba383010 || id == 0x6f384a3d)                   ? S::ScaleY
                                                                                   : S::Rotation;
            bool alpha = prop == S::Transparency;
            bool turn = id == 0x661afb43 && n == 4;
            if (n < 2 ||
                n > (series ? 129u
                     : turn ? 4u
                            : 3u) ||
                (turn && (args[3].i < 0 || args[3].i > 1)))
                return invalid();
            if (!alpha)
                s.transformed = true;
            Curve curve;
            curve.origin = now;
            int total = 0;
            for (size_t j = 1; j < (turn ? 3 : n); j += 2) {
                if (series && j + 1 == n && args[j].i == -1 && !curve.points.empty())
                    break;
                float v = alpha ? float(args[j].i) : args[j].asReal();
                int ms = j + 1 < n ? args[j + 1].i : series ? -1 : 0;
                if (!isfinite(v) ||
                    (alpha ? (v < 0 || v > 255)
                           : abs(v) > (prop == S::Rotation ? 36000.f : 64.f)) ||
                    ms > 600000 || ms < -1 || (ms == -1 && (!series || j + 2 < n)))
                    return invalid();
                if (ms == -1) {
                    if (!alpha && !curve.points.empty())
                        break;
                } else if (id == 0xa30a7d75) {
                    if (ms < total)
                        return invalid();
                    total = ms;
                } else
                    total += ms;
                if (total > 600000 || now > INT32_MAX - 600000)
                    return invalid();
                curve.points.push_back({v, now + total});
            }
            curve.repeat = turn && args[3].i && total > 0;
            s.base[prop] = s.value(prop, now);
            s.curves[prop] = std::move(curve);
        }
        }
        return true;
    }
};
} // namespace ocha::majiro
