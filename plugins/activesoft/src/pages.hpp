#pragma once
#include "expression.hpp"

namespace activesoft {
// A page number is an off-screen bitmap handle. The source of a transfer
// remains intact even for overlapping regions in the same page.
struct Pages {
    map<int, shared_ptr<Image>> bitmaps;
    map<int, int> masks;
    map<int, string> files;
    size_t pixels = 0;
    int firstFree() const {
        for (int i = 1; i < 65536; ++i)
            if (!bitmaps.contains(i) && !bitmaps.contains(i + 1))
                return i;
        return -1;
    }
    const Image *find(int id) const {
        auto p = bitmaps.find(id);
        return p == bitmaps.end() ? nullptr : p->second.get();
    }
    Image *edit(int id) {
        auto p = bitmaps.find(id);
        if (p == bitmaps.end())
            return nullptr;
        if (p->second.use_count() != 1)
            p->second = make_shared<Image>(*p->second);
        return p->second.get();
    }
    void erase(int id) {
        if (auto t = find(id))
            pixels -= t->rgba.size();
        bitmaps.erase(id);
        masks.erase(id);
        files.erase(id);
    }
    bool replace(int id, Image image) {
        if (id < 0 || bitmaps.size() >= 2048)
            return false;
        erase(id);
        if (pixels + image.rgba.size() > 32u << 20)
            return false;
        pixels += image.rgba.size();
        bitmaps[id] = make_shared<Image>(std::move(image));
        return true;
    }
    bool create(int id, int w, int h) {
        if (w <= 0 || h <= 0 || u64(w) * h > 8u << 20)
            return false;
        Image out;
        out.w = w;
        out.h = h;
        out.rgba.resize(size_t(w) * h, 0xff000000);
        return replace(id, std::move(out));
    }
    bool load(int id, const Program &p, string key, int x = -1, int y = -1) {
        Image image;
        if (!p.graphic(key) || !decode(p, key, image))
            return false;
        if (x < 0 && y < 0) {
            if (!replace(id, std::move(image)))
                return false;
            files[id] = key;
            return true;
        }
        string stem = key.substr(0, key.rfind('.'));
        if (!p.files.contains(stem + "_.ed8")) {
            if (!copy(image, 0, 0, int(image.w), int(image.h), id, x, y))
                return false;
            files[id] = key;
            return true;
        }
        files.erase(id);
        Image alpha;
        auto dest = edit(id);
        if (!dest || !decode(p, stem + "_.ed8", alpha) || image.w != alpha.w ||
            image.h != alpha.h || !region(*dest, x, y, image.w, image.h))
            return false;
        for (u32 j = 0; j < image.h; ++j)
            for (u32 i = 0; i < image.w; ++i) {
                auto &pixel = dest->rgba[(j + y) * dest->w + i + x];
                auto index = j * image.w + i;
                pixel = mix(pixel, image.rgba[index], alpha.rgba[index] & 255);
            }
        return true;
    }
    static u32 mix(u32 previous, u32 incoming, u32 amount) {
        u32 result = 0xff000000;
        for (unsigned shift = 0; shift < 24; shift += 8) {
            auto a = (previous >> shift) & 255, b = (incoming >> shift) & 255;
            result |= ((a * (255 - amount) + b * amount + 127) / 255) << shift;
        }
        return result;
    }
    static bool region(const Image &in, int x, int y, int w, int h) {
        return w > 0 && h > 0 && x >= 0 && y >= 0 && u64(x) + w <= in.w && u64(y) + h <= in.h;
    }
    bool copy(const Image &source, int x, int y, int w, int h, int dest, int left, int top) {
        if (!region(source, x, y, w, h))
            return false;
        files.erase(dest);
        auto target = edit(dest);
        if (!target || !region(*target, left, top, w, h))
            return false;
        for (int j = 0; j < h; ++j)
            copy_n(source.rgba.begin() + (y + j) * source.w + x, w,
                   target->rgba.begin() + (top + j) * target->w + left);
        return true;
    }
    bool blit(const vector<int> &a) {
        auto pos = bitmaps.find(a[0]);
        if (pos == bitmaps.end())
            return false;
        auto hold = pos->second;
        return copy(*hold, a[1], a[2], a[3], a[4], a[5], a[6], a[7]);
    }
    bool fill(const vector<int> &a) {
        auto out = edit(a[0]);
        if (!out || !region(*out, a[1], a[2], a[3], a[4]))
            return false;
        for (int j = 0; j < a[4]; ++j)
            fill_n(out->rgba.begin() + (a[2] + j) * out->w + a[1], a[3], 0xff000000 | u32(a[5]));
        return true;
    }
    bool mask(int id, int alpha) {
        auto base = find(id), value = find(alpha);
        if (!base || !value || base->w != value->w || base->h != value->h)
            return false;
        masks[id] = alpha;
        return true;
    }
    bool composite(int id, Image &out) const {
        auto image = find(id);
        if (!image)
            return false;
        out = *image;
        if (auto it = masks.find(id); it != masks.end()) {
            auto m = find(it->second);
            if (!m || m->w != out.w || m->h != out.h)
                return false;
            for (size_t i = 0; i < out.rgba.size(); ++i)
                out.rgba[i] = (out.rgba[i] & 0xffffff) | ((m->rgba[i] & 255) << 24);
        }
        return true;
    }
};
struct Object {
    int bitmap = 0, x = 0, y = 0, w = -1, h = -1, priority = 0;
    int oldX = 0, oldY = 0, moveMs = 0, alpha = 255, oldAlpha = 255, fadeMs = 0;
    bool visible = true;
    vector<array<int, 6>> regions;
    vector<array<string, 4>> callbacks;
};
struct TextRun {
    string value;
    int x, y, points;
    u32 color, shadow;
};
struct ScreenState {
    Pages pages;
    shared_ptr<const Image> visible, previous, threshold;
    u32 previousColor = 0xff000000;
    array<int, 4> clip{0, 0, 640, 480};
    int weight = 0, step = 0;
    bool refresh = true, nativePages = false;
    bool flip(int page) {
        if (!pages.find(page))
            return false;
        previous = visible;
        auto source = pages.bitmaps.at(page);
        if (!Pages::region(*source, clip[0], clip[1], clip[2], clip[3]))
            return false;
        if (clip == array<int, 4>{0, 0, 640, 480})
            visible = source;
        else {
            auto combined = make_shared<Image>();
            combined->w = 640;
            combined->h = 480;
            if (previous && previous->w == 640 && previous->h == 480)
                *combined = *previous;
            else
                combined->rgba.resize(640 * 480, previousColor);
            for (int y = clip[1]; y < clip[1] + clip[3]; ++y)
                copy_n(source->rgba.begin() + y * source->w + clip[0], clip[2],
                       combined->rgba.begin() + y * 640 + clip[0]);
            visible = std::move(combined);
        }
        threshold.reset();
        return true;
    }
    map<int, Object> objects;
    vector<TextRun> lines;
    map<u32, vector<int>> layout;
    bool hidden = false, blockMenu = false, skip = false;
    bool saveEnabled = true, historyEnabled = true;
    int color = 0xffffff, shadow = 0, fontSize = 20, originX = 0, originY = 0;
    vector<string> gallery;
    map<string, int> musicTracks, voiceGroups;
};
} // namespace activesoft
