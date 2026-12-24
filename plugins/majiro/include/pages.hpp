#pragma once
#include "archive.hpp"
#include "../../shared/runtime/scene_state.hpp"
#include "../../shared/runtime/image.hpp"

namespace ocha::majiro {

struct Box {
    int x = 0, y = 0, w = 0, h = 0;
    bool valid() const {
        return x >= -65536 && x <= 65536 && y >= -65536 && y <= 65536 && w > 0 && w <= 65536 &&
               h > 0 && h <= 65536;
    }
    bool full(int width, int height) const { return !x && !y && w == width && h == height; }
};
struct Picture;
struct Paper;
struct Slice {
    shared_ptr<const Paper> source;
    Box clip;
};
struct TextStamp;
struct Blit {
    Slice image;
    Box dest;
    u32 color = 0;
    bool alphaOnly = false;
    float opacity = 1, rotation = 0;
    bool flipX = false, flipY = false;
    int blend = 0;
    bool replace = false;
    shared_ptr<const TextStamp> caption{};
    int tone = -1, block = 0;
    u32 low = 0, high = 0, seed = 0;
    shared_ptr<const array<u8, 256>> lookup{};
};

// A page is a deferred drawing list. Copies hold the source as it looked
// when grp_copy ran, even after page_release or a later write to the same page.
struct Paper {
    int w = 0, h = 0, depth = 0;
    bool alpha = false, indexed = false;
    int blend = 0, maskId = 0;
    shared_ptr<const Paper> mask, alphaOf;
    string file;
    vector<Blit> blits;
    shared_ptr<const Picture> screen;
};
// System layers are created by PIC and CONSOLE separately from the sprites
// allocated by the script. Retain their independent positions across draws.
enum class Plane { Background, Message, Speaker, Face, Count };
constexpr int handle(Plane plane) { return 0x2000000 + int(plane); }
struct Picture : Scene {
    array<Sprite, size_t(Plane::Count)> planes{};
    const Sprite &plane(Plane id) const { return planes[size_t(id)]; }
    map<int, Slice> tiles;
    vector<Blit> paint;
    int actorX = 0, actorY = 0;
    void remove(int slot) {
        Scene::remove(slot);
        tiles.erase(slot);
    }
    void setBackground(const string &key) {
        Scene::setBackground(key);
        tiles.clear();
        paint.clear();
        actorX = actorY = 0;
    }
};

inline bool dimensions(const Archive &arc, const string &key, int &w, int &h) {
    if (key.empty())
        return false;
    for (auto ext : {".rct", ".rc8", ".bmp", ".png", ".jpg", ".jpeg", ".webp"}) {
        auto f = arc.find(key + ext);
        if (!f)
            continue;
        u8 head[32]{};
        int n = int(min<u32>(sizeof head, f->size));
        if (n < 16 || runtime::readFileAt(f->path.c_str(), f->offset, head, n) != n)
            return false;
        if (!memcmp(head, "\x98\x5a\x92\x9a", 4) &&
            (!memcmp(head + 4, "TC0", 3) || !memcmp(head + 4, "8_00", 4))) {
            w = int(le(head + 8));
            h = int(le(head + 12));
        } else if (n >= 26 && head[0] == 'B' && head[1] == 'M') {
            w = int(le(head + 18));
            int y = int(le(head + 22));
            if (y == INT32_MIN)
                return false;
            h = abs(y);
        } else if (n >= 24 && !memcmp(head, "\x89PNG\r\n\x1a\n", 8)) {
            auto be = [](const u8 *p) {
                return int(u32(p[0]) << 24 | u32(p[1]) << 16 | u32(p[2]) << 8 | p[3]);
            };
            w = be(head + 16);
            h = be(head + 20);
        } else {
            Image img;
            if (!loadImage(arc, key, img))
                return false;
            w = int(img.w);
            h = int(img.h);
        }
        return w > 0 && h > 0 && w <= 32768 && h <= 32768 && u64(w) * h <= (8u << 20);
    }
    return false;
}

struct Pages {
    map<int, shared_ptr<Paper>> live;
    int serial = 0;
    u64 revision = 0;
    static constexpr int alphaPlane = 1 << 24;
    // Zero is also the default value of an uninitialised script variable.
    // The screen needs a distinct handle for page_is_exist and page_release.
    static constexpr int front = 1 << 26;
    int add(int w, int h, bool alpha, string file = {}) {
        if (w <= 0 || h <= 0 || w > 32768 || h > 32768 || u64(w) * h > (8u << 20) ||
            live.size() >= 256 || serial >= 1000000)
            return 0;
        auto p = make_shared<Paper>();
        p->w = w;
        p->h = h;
        p->alpha = alpha;
        p->file = std::move(file);
        live.emplace(++serial, std::move(p));
        return serial;
    }
    int open(const Archive &arc, const string &name, bool alpha) {
        int w = 0, h = 0;
        int id = dimensions(arc, name, w, h) ? add(w, h, alpha, name) : 0;
        if (id && !alpha && arc.find(name + ".rc8") && !arc.find(name + ".rct"))
            live.at(id)->indexed = true;
        return id;
    }
    shared_ptr<const Paper> get(int id) const {
        if (id & alphaPlane) {
            auto base = get(id & ~alphaPlane);
            if (!base || !base->alpha || base->depth >= 24)
                return {};
            if (base->mask)
                return base->mask;
            auto channel = make_shared<Paper>();
            channel->w = base->w;
            channel->h = base->h;
            channel->depth = base->depth + 1;
            channel->indexed = true;
            channel->alphaOf = std::move(base);
            return channel;
        }
        auto it = live.find(id);
        return it == live.end() ? nullptr : it->second;
    }
    Paper &change(int id) {
        ++revision;
        auto &sheet = live.at(id);
        if (sheet.use_count() > 1)
            sheet = make_shared<Paper>(*sheet);
        return *sheet;
    }
    void syncMasks(int id) {
        for (auto &[owner, p] : live) {
            if (p->maskId == id && owner != id) {
                auto &base = change(owner);
                base.mask = get(id);
                if (!base.mask)
                    base.maskId = 0;
                else
                    base.depth = max(base.depth, base.mask->depth + 1);
            }
        }
    }
    bool write(Picture &scene, int id, Blit op) {
        if (!op.dest.valid() || (op.image.source && !op.image.clip.valid()))
            return false;
        if (id == front || id == 0) {
            if (scene.paint.size() >= 128)
                return false;
            scene.paint.push_back(std::move(op));
            return true;
        }
        op.alphaOnly = (id & alphaPlane) != 0;
        id &= ~alphaPlane;
        if (!live.contains(id) || (op.alphaOnly && !live.at(id)->alpha))
            return false;
        auto dest = &change(id);
        if (op.alphaOnly && dest->maskId) {
            id = dest->maskId;
            dest = &change(id);
            op.alphaOnly = false;
        }
        if (!op.caption && !op.alphaOnly && !op.blend && op.opacity == 1 && op.rotation == 0 &&
            (!op.image.source || op.replace || !op.image.source->alpha) &&
            op.dest.full(dest->w, dest->h)) {
            dest->file.clear();
            dest->blits.clear();
            dest->screen.reset();
            dest->alphaOf.reset();
            dest->depth = dest->mask ? dest->mask->depth + 1 : 0;
        }
        if (!op.alphaOnly && !op.blend && !op.rotation && op.opacity == 1 &&
            (op.replace || (!op.image.source && (op.color >> 24) == 255))) {
            // A sweep may replace the same strip hundreds of times. Keep
            // uncovered strips and snapshots already owned by other pages.
            auto &r = op.dest;
            erase_if(dest->blits, [&](const Blit &old) {
                auto &q = old.dest;
                return !old.rotation && q.x >= r.x && q.y >= r.y && q.x + q.w <= r.x + r.w &&
                       q.y + q.h <= r.y + r.h;
            });
        }
        if (dest->blits.size() >= 2048)
            return false;
        if (auto &src = op.image.source) {
            if (src->depth >= 24)
                return false;
            dest->depth = max(dest->depth, src->depth + 1);
        }
        dest->blits.push_back(std::move(op));
        if (dest->indexed)
            syncMasks(id);
        return true;
    }
    static shared_ptr<const Paper> capture(const Picture &scene, int width, int height) {
        auto frame = make_shared<Paper>();
        frame->w = width;
        frame->h = height;
        for (auto &[i, part] : scene.tiles)
            if (part.source)
                frame->depth = max(frame->depth, part.source->depth + 1);
        for (auto &op : scene.paint)
            if (op.image.source)
                frame->depth = max(frame->depth, op.image.source->depth + 1);
        if (frame->depth >= 12)
            return {};
        frame->screen = make_shared<Picture>(scene);
        return frame;
    }

    // Each tile samples three coordinate pairs. Advance the script number
    // generator now, even if the page will only be drawn after a restore.
    static void noise(u32 &seed, u32 samples) {
        u32 mul = 214013, add = 2531011;
        for (; samples; samples >>= 1) {
            if (samples & 1)
                seed = seed * mul + add;
            add *= mul + 1;
            mul *= mul;
        }
    }
    bool mosaic(Picture &scene, int src, int dest, Box from, int x, int y, int block, u32 &seed) {
        auto s = get(src), d = get(dest);
        if (!s || !d || block <= 0 || block > 32768 || !from.valid() || x < -65536 || x > 65536 ||
            y < -65536 || y > 65536)
            return false;
        int l = max({0, -x, -from.x}), t = max({0, -y, -from.y});
        int w = min({from.w, s->w - from.x, d->w - x}) - l;
        int h = min({from.h, s->h - from.y, d->h - y}) - t;
        if (w <= 0 || h <= 0)
            return true;
        Blit op{{s, {from.x + l, from.y + t, w, h}}, {x + l, y + t, w, h}};
        op.block = block;
        op.seed = seed;
        op.replace = true;
        auto count = [&](int length) {
            return (length + (block - length % block / 2) % block + block - 1) / block;
        };
        noise(seed, 6u * count(w) * count(h));
        return write(scene, dest, std::move(op));
    }
    template <class Values, class Result>
    bool run(u32 id, const Values &a, const Archive &arc, Picture &scene, int width, int height,
             Result &ret, bool &failed) {
        size_t n = a.size();
        auto bad = [&]() {
            failed = true;
            return true;
        };
        auto arg = [&](size_t i) { return i < n ? a[i].i : 0; };
        auto file = [&](size_t i) {
            string s = i < n ? resourceName(a[i].s) : string{};
            auto p = s.rfind('.');
            if (p != string::npos && arc.hasImage(s.substr(0, p)))
                s.resize(p);
            return s;
        };
        int slot = arg(0);
        switch (id) {
        case 0x8c283f7f:
        case 0xe06200c4:
            if (n)
                return bad();
            ret = id == 0x8c283f7f ? height : width;
            break;
        case 0x3e11f2c5: // get_frontbuffer
            if (n)
                return bad();
            ret = front;
            break;
        case 0x83d81f59:
        case 0xf94b3586: // page_create, page_create_withalfa
            if (n < 2 || n > 3)
                return bad();
            ret = add(slot, arg(1), id == 0xf94b3586);
            if (!ret.i)
                return bad();
            live.at(ret.i)->indexed = n == 3 && !arg(2);
            break;
        case 0xdad96289:
        case 0x57efa275: // page_create_file, withalfa
            if (n != 1)
                return bad();
            ret = open(arc, file(0), id == 0x57efa275);
            if (!ret.i)
                return bad();
            break;
        case 0x8d84b83f:
            if (n != 1)
                return bad();
            ret = int(slot == front || bool(get(slot)));
            break;
        case 0xc50dfd06: // page_release
            ++revision;
            if (n != 1 || !live.erase(slot))
                return bad();
            syncMasks(slot);
            break;
        case 0xf9705332: { // page_set_antidata
            auto p = get(slot), mask = get(arg(1));
            if (n != 2 || !p || p->indexed || !live.contains(slot) ||
                (arg(1) && (!mask || !live.contains(arg(1)) || !mask->indexed || mask->w != p->w ||
                            mask->h != p->h || mask->depth >= 24)))
                return bad();
            auto &base = change(slot);
            base.mask = mask;
            base.maskId = arg(1);
            base.alpha = mask != nullptr;
            if (mask)
                base.depth = max(base.depth, mask->depth + 1);
            break;
        }
        case 0x70612db5: { // get_alfapage
            auto p = get(slot);
            if (n != 1 || !p)
                return bad();
            ret = p->maskId ? p->maskId : p->alpha ? (slot | alphaPlane) : 0;
            break;
        }
        case 0x5e4e3063: // page_drawmode
            if (n != 2 || !live.contains(slot) || arg(1) < 0 || arg(1) > 4)
                return bad();
            change(slot).blend = arg(1);
            break;
        case 0x539b07bc:
        case 0xce94e6ca: { // pic_len_x, pic_len_y
            if (n != 1)
                return bad();
            int w = 0, h = 0;
            if (dimensions(arc, file(0), w, h))
                ret = id == 0x539b07bc ? w : h;
            break;
        }
        case 0xf8fd08f6:
        case 0x65f2e980: {
            if (n != 1)
                return bad();
            auto p = get(slot);
            if (slot && slot != front && !p)
                return bad();
            ret = id == 0xf8fd08f6 ? (p ? p->w : width) : (p ? p->h : height);
            break;
        }
        case 0xda675785:   // grp_modcopy
        case 0x30636d6e:   // grp_extcopy
        case 0x56bbba3a:   // grp_copy
        case 0xac796720: { // grp_modify_copy
            bool scaled = id == 0xda675785, modify = scaled || id == 0xac796720,
                 extended = id == 0x30636d6e;
            if (modify ? n != (scaled ? 10 : 13) : (n < 6 || n > (extended ? 9 : 8)))
                return bad();
            auto src = slot && slot != front ? get(slot) : capture(scene, width, height);
            if (!src)
                return bad();
            Box from{arg(1), arg(2), arg(3), arg(4)};
            int anti = extended ? arg(8) : 0;
            if (!from.valid() || anti < 0 || anti > 255 || (modify && arg(10)))
                return bad();
            int dx = n > 6 ? arg(6) : from.x, dy = n > 7 ? arg(7) : from.y;
            if (dx < -65536 || dy < -65536 || dx > 65536 || dy > 65536)
                return bad();
            if (!modify) {
                int left = max(0, -from.x), top = max(0, -from.y);
                from.x += left;
                from.y += top;
                from.w -= left;
                from.h -= top;
                dx += left;
                dy += top;
            }
            if (from.x < 0 || from.y < 0)
                return bad();
            from.w = min(from.w, src->w - from.x);
            from.h = min(from.h, src->h - from.y);
            if (from.w <= 0 || from.h <= 0)
                break;
            Box to{dx, dy, modify ? arg(8) : from.w, modify ? arg(9) : from.h};
            Blit op{{src, from}, to};
            op.opacity = 1 - anti / 255.f;
            op.replace = !extended;
            if (!write(scene, arg(5), std::move(op)))
                return bad();
            break;
        }
        case 0x5eb974f7: { // pic_unpack
            if (n != 2 && n != 4)
                return bad();
            int i = open(arc, file(1), true);
            if (!i)
                return bad();
            auto src = get(i);
            live.erase(i);
            if (!write(scene, slot,
                       {{src, {0, 0, src->w, src->h}}, {arg(2), arg(3), src->w, src->h}}))
                return bad();
            break;
        }
        case 0xfd128a61: { // grp_sepia
            auto p = get(slot);
            if (!p || p->indexed || (n != 7 && n != 8) || arg(1) < -65536 || arg(1) > 65536 ||
                arg(2) < -65536 || arg(2) > 65536 || arg(3) < 0 || arg(4) < 0)
                return bad();
            int l = max(0, arg(1)), t = max(0, arg(2));
            int w = min(p->w, arg(1) + min(131072, arg(3))) - l;
            int h = min(p->h, arg(2) + min(131072, arg(4))) - t;
            if (w <= 0 || h <= 0)
                break;
            Box rect{l, t, w, h};
            Blit op{{p, rect}, rect};
            op.tone = clamp(arg(7), 0, 255);
            op.low = u32(arg(5));
            op.high = u32(arg(6));
            op.replace = true;
            if (!write(scene, slot, std::move(op)))
                return bad();
            break;
        }
        case 0x61bae53c: // grp_mulboxfill
        case 0xd01be374:
        case 0xfddf6c40: { // grp_boxfill, grp_extboxfill
            if (n != 6 && n != 7)
                return bad();
            auto p = get(slot & ~alphaPlane);
            if (slot && slot != front && !p)
                return bad();
            Box to{arg(1), arg(2), min(arg(3), p ? p->w : width), min(arg(4), p ? p->h : height)};
            u32 color = u32(arg(5)) & 0xffffffu;
            if (n == 6)
                color |= 0xff000000u;
            else
                color |= u32(clamp(arg(6), 0, 255)) << 24;
            if (p && p->indexed)
                color = (color & 0xff000000u) | (color & 255u) * 0x010101u;
            Blit op{{}, to, color};
            if (id == 0x61bae53c)
                op.blend = 3;
            if (!write(scene, slot, std::move(op)))
                return bad();
            break;
        }
        default:
            return false;
        }
        return true;
    }
};
} // namespace ocha::majiro
