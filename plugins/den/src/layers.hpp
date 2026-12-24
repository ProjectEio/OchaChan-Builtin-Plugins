#pragma once
#include "script.hpp"

namespace den {
struct Ramp {
    float from = 0, to = 0;
    int ticks = 0;
    Ramp(float v = 0) : from(v), to(v) {}
    float get(float t) const {
        return ticks && t < ticks ? from + (to - from) * max(0.f, t) / ticks : to;
    }
    void move(float v, int duration = 0) {
        if (!duration)
            from = v;
        to = v;
        ticks = duration;
    }
    void elapse(int amount) {
        from = get(float(amount));
        ticks = max(0, ticks - amount);
    }
};
struct View;
struct Layer {
    const Picture *picture = nullptr, *mask = nullptr;
    shared_ptr<const View> still;
    shared_ptr<const vector<const Picture *>> frames;
    int w = 0, h = 0, mode = 0, blend = 0, effect = 0, variant = 0, erase = 0;
    int age = 0, blink = -1;
    u32 fill = 0xff000000;
    bool visible = true, running = true;
    Ramp x, y, dx, dy, ox, oy, sx = 1, sy = 1, rx, ry, rz, opacity = 1;
    int remaining() const {
        return max({x.ticks, y.ticks, dx.ticks, dy.ticks, ox.ticks, oy.ticks, sx.ticks, sy.ticks,
                    rx.ticks, ry.ticks, rz.ticks, opacity.ticks});
    }
    void elapse(int ticks) {
        if (!running)
            return;
        age = min(10000000, age + ticks);
        for (auto a : {&x, &y, &dx, &dy, &ox, &oy, &sx, &sy, &rx, &ry, &rz, &opacity})
            a->elapse(ticks);
    }
    void place(const Picture &p) {
        picture = &p;
        w = p.body.width();
        h = p.body.height();
        if (p.actor) {
            ox = float(p.pivotX);
            oy = float(p.pivotY);
            x = float(p.startX);
            y = float(p.startY);
        }
    }
};
struct Camera {
    Ramp x = 320, y = 240, z, blur, distort;
    int shakeX = 0, shakeY = 0, shakeZ = 0, period = 0, age = 0;
    int blurType = -1, centerX = 320, centerY = 240;
    int frequency = 0, amplitude = 0;
    int remaining() const { return max({x.ticks, y.ticks, z.ticks, blur.ticks, distort.ticks}); }
    void elapse(int ticks) {
        age = min(10000000, age + ticks);
        for (auto r : {&x, &y, &z, &blur, &distort})
            r->elapse(ticks);
    }
};
struct View {
    map<int, Layer, greater<int>> layers;
    Camera camera;
    int depth = 0, blend = 0;
    int remaining() const {
        int ticks = camera.remaining();
        for (auto &[slot, l] : layers)
            if (l.running)
                ticks = max(ticks, l.remaining());
        return ticks;
    }
    void elapse(int ticks) {
        camera.elapse(ticks);
        depth = 0;
        for (auto it = layers.begin(); it != layers.end();) {
            auto &l = it->second;
            l.elapse(ticks);
            if (l.erase && !l.opacity.ticks)
                it = layers.erase(it);
            else {
                if (l.still)
                    depth = max(depth, l.still->depth + 1);
                ++it;
            }
        }
    }
    // Frame stacks are consecutive numbered BMPs within the SEC subdirectory
    // for the requested variant. Never combine directories with matching suffixes.
    bool sequence(Program &game, Layer &l, int mode, int variant) {
        if (mode != 13 || variant < 0 || variant > 98)
            return false;
        auto suffix = pad(variant + 1, 2);
        string directory;
        map<int, string> ordered;
        for (auto &[key, file] : game.files) {
            if (!key.starts_with("sec/") || !key.ends_with(".bmp"))
                continue;
            string dir = key.substr(0, key.rfind('/'));
            if (!dir.ends_with(suffix))
                continue;
            if (directory.empty())
                directory = dir;
            else if (directory != dir)
                return false;
            auto pos = key.rfind('_');
            if (pos == key.npos || pos < dir.size() || pos + 1 >= key.size() - 4)
                return false;
            int n;
            if (!decimal(string_view(key).substr(pos + 1, key.size() - pos - 5), n) || n < 0 ||
                n >= 4096 || !ordered.emplace(n, key).second)
                return false;
        }
        if (ordered.empty())
            return false;
        auto frames = make_shared<vector<const Picture *>>();
        for (auto &[i, k] : ordered) {
            auto p = game.picture(k);
            if (!p || i != int(frames->size()) || (i && (l.w != p->w || l.h != p->h)))
                return false;
            if (!i)
                l.place(*p);
            frames->push_back(p);
        }
        l.frames = std::move(frames);
        return true;
    }
    bool effect(Program &game, Layer &l, int id, int variant) {
        string name;
        switch (id) {
        case 13:
            if (variant != 1 && variant != 2)
                return false;
            name = "parts0" + to_string(variant);
            break;
        case 26:
            if (variant < 0 || variant > 2)
                return false;
            name = "parts" + to_string(variant) + "0";
            break;
        case 75:
            name = "system/stamp/bg.bmp";
            break;
        case 76:
            if (variant < 0 || variant > 1)
                return false;
            name = "parts" + to_string(1 + variant) + "2";
            break;
        default:
            return false;
        }
        auto key = id == 75 ? name : "adv/effect/" + pad(id, 3) + "/" + name + ".png";
        auto p = game.picture(key);
        if (!p)
            return false;
        l.effect = id;
        l.variant = variant;
        l.place(*p);
        return true;
    }
    bool command(Program &game, const Instruction &c) {
        auto &n = c.n;
        int slot = n[0], a = n[1], b = n[2], d = n[3];
        auto time = [](int v) { return v >= 0 && v <= 216000; };
        auto color = [](int v) { return v >= 0 && v < 256; };
        auto coord = [](int v) { return v >= -65536 && v <= 65536; };
        auto &cam = camera;
        switch (c.op) {
        case Op::Camera:
            if (slot == -1 && c.argc == 1) {
                cam.x = 320;
                cam.y = 240;
                cam.z = 0;
                cam.shakeX = cam.shakeY = cam.shakeZ = cam.period = 0;
                return true;
            }
            if (c.argc != 5 || !time(n[4]) || !coord(a) || !coord(b) || d < -500 || d > 500)
                return false;
            if (slot == 0) {
                cam.x.move(float(a), n[4]);
                cam.y.move(float(b), n[4]);
                cam.z.move(float(d), n[4]);
                return true;
            }
            if (slot != 2 || !n[4])
                return false;
            cam.shakeX = a;
            cam.shakeY = b;
            cam.shakeZ = d;
            cam.period = n[4];
            cam.age = 0;
            return true;
        case Op::Blur:
            if (slot < -1 || slot > 3 || !coord(a) || !coord(b))
                return false;
            cam.blurType = slot;
            cam.centerX = c.argc == 3 ? a : 320;
            cam.centerY = c.argc == 3 ? b : 240;
            return true;
        case Op::BlurAlpha:
            if (slot < 0 || slot > 100 || !time(a))
                return false;
            cam.blur.move(slot * .01f, a);
            return true;
        case Op::Yugami:
            if (!time(d) || !coord(slot) || !coord(a) || !coord(b))
                return false;
            cam.frequency = a;
            cam.amplitude = b;
            cam.distort.move(float(slot), d);
            return true;
        case Op::YugamiEnd:
            if (!time(slot))
                return false;
            cam.distort.move(0, slot);
            return true;
        case Op::BltMode:
            if (a < 0 || a > 1)
                return false;
            if (slot == -1) {
                blend = a;
                return true;
            }
            break;
        default:
            break;
        }
        if (slot < 0 || slot > 255 || (layers.size() >= 64 && !layers.contains(slot)))
            return false;
        if (c.op == Op::LayerReset) {
            layers.erase(slot);
            return true;
        }
        if (c.op == Op::SnapShot) {
            if (depth >= 6)
                return false;
            auto image = make_shared<View>(*this);
            Layer snap;
            snap.w = 640;
            snap.h = 480;
            snap.still = std::move(image);
            layers.insert_or_assign(slot, std::move(snap));
            ++depth;
            return true;
        }
        if (c.op == Op::Load || c.op == Op::LoadBG2 || c.op == Op::Create || c.op == Op::Effect ||
            c.op == Op::LoadAnimation) {
            Layer l;
            if (c.op == Op::Create) {
                if (a <= 0 || b <= 0 || a > 8192 || b > 8192 || u64(a) * b > 8u << 20 ||
                    !color(d) || !color(n[4]) || !color(n[5]))
                    return false;
                l.fill = 0xff000000u | u32(n[5]) << 16 | u32(n[4]) << 8 | u32(d);
                l.w = a;
                l.h = b;
            } else if (c.op == Op::Effect) {
                if (d || !effect(game, l, a, b))
                    return false;
            } else if (c.op == Op::LoadAnimation) {
                if (!sequence(game, l, a, b))
                    return false;
            } else {
                auto p = game.image(c.value);
                if (!p)
                    return false;
                l.place(*p);
                l.mode = c.op == Op::LoadBG2 ? 2 : 1;
            }
            layers.insert_or_assign(slot, std::move(l));
            return true;
        }
        auto it = layers.find(slot);
        if (it == layers.end())
            return c.op == Op::Erase;
        auto &l = it->second;
        switch (c.op) {
        case Op::LayerState:
            l.running = a;
            l.visible = b;
            return true;
        case Op::LayerSkip:
            if (!l.frames || a < 0 || size_t(a) >= l.frames->size())
                return false;
            l.age = a;
            return true;
        case Op::BltMode:
            l.blend = a;
            return true;
        case Op::Erase:
            if ((a != 1 && a != 5 && a != 6) || !time(b) || (a == 6) != (c.argc == 4))
                return false;
            if (a == 6 && !(l.mask = game.image(c.value)))
                return false;
            if (!b)
                layers.erase(it);
            else {
                l.opacity.move(0, b);
                l.erase = a;
            }
            return true;
        case Op::Alpha:
            if (a < 0 || a > 100 || !time(b))
                return false;
            l.opacity.move(a * .01f, b);
            l.erase = 0;
            l.mask = nullptr;
            return true;
        case Op::EyeBlink:
            l.blink = l.age;
            return true;
        case Op::Rotate: {
            if (!time(n[5]) || abs(a) + abs(b) + abs(d) != 1 || !coord(n[4]))
                return false;
            auto &angle = a ? l.rx : b ? l.ry : l.rz;
            angle.move(float((a + b + d) * n[4]), n[5]);
            return true;
        }
        case Op::Scroll:
        case Op::ScrollEx:
        case Op::Offset:
        case Op::Scale: {
            if (!coord(a) || !coord(b) || !time(d))
                return false;
            if (c.op == Op::Scale) {
                l.sx.move(a * .001f, d);
                l.sy.move(b * .001f, d);
            } else if (c.op == Op::Offset) {
                l.ox.move(float(a), d);
                l.oy.move(float(b), d);
            } else if (c.op == Op::ScrollEx) {
                l.dx.move(float(a), d);
                l.dy.move(float(b), d);
            } else {
                l.x.move(float(a), d);
                l.y.move(float(b + (l.picture && l.picture->actor ? l.picture->startY : 0)), d);
            }
            return true;
        }
        default:
            return false;
        }
    }
};
} // namespace den
