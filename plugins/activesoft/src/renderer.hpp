#pragma once
#include "machine.hpp"

namespace activesoft {
// A98 video pages are 640x480. Blend in page coordinates, then scale once
// into the 4:3 area of the host surface. Keep masks at source resolution.
struct Canvas {
    static constexpr int w = Player::width, h = Player::height;
    static u32 pixel(const shared_ptr<const Image> &image, u32 solid, int x, int y) {
        if (!image || x < 0 || y < 0 || u32(x) >= image->w || u32(y) >= image->h)
            return solid;
        return image->rgba[y * image->w + x];
    }
    static void render(const Player &vm, Image &out, float progress) {
        auto &state = vm.screen;
        float t = clamp(progress, 0.f, 1.f);
        out.w = w;
        out.h = h;
        out.rgba.resize(w * h);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                u32 to = pixel(state.visible, vm.scene.clearColor, x, y);
                u32 &dest = out.rgba[y * w + x];
                if (t >= 1 || !vm.scene.fadeMs) {
                    dest = to;
                    continue;
                }
                u32 from = pixel(state.previous, state.previousColor, x, y);
                int opacity = int(t * 255 + .5f);
                if (state.threshold && t > 0) {
                    int threshold = pixel(state.threshold, 0, x, y) & 255;
                    if (state.step < 0)
                        threshold = 255 - threshold;
                    int width = max(1, state.weight);
                    auto k = int((255 + width) * t) - threshold;
                    opacity = clamp((k * 255) / width, 0, 255);
                }
                dest = Pages::mix(from, to, u32(opacity));
            }
    }
    static void sprites(const Player &vm, Image &out, u64 ms) {
        auto &screen = vm.screen;
        if (!screen.refresh)
            return;
        vector<const Object *> draw;
        for (auto &[id, object] : screen.objects)
            if (object.visible && screen.pages.find(object.bitmap))
                draw.push_back(&object);
        stable_sort(draw.begin(), draw.end(),
                    [](auto a, auto b) { return a->priority < b->priority; });
        for (auto obj : draw) {
            const Image *sprite = screen.pages.find(obj->bitmap);
            const Image *alpha = nullptr;
            if (auto it = screen.pages.masks.find(obj->bitmap); it != screen.pages.masks.end()) {
                alpha = screen.pages.find(it->second);
                if (!alpha || alpha->w != sprite->w || alpha->h != sprite->h)
                    continue;
            }
            auto tween = [&](int start, int end, int duration) {
                if (duration <= 0 || ms >= u64(duration))
                    return end;
                return int(int64_t(start) + (int64_t(end) - start) * int64_t(ms) / duration);
            };
            int x = tween(obj->oldX, obj->x, obj->moveMs),
                y = tween(obj->oldY, obj->y, obj->moveMs);
            int opacity = tween(obj->oldAlpha, obj->alpha, obj->fadeMs);
            if (opacity <= 0 || x >= w || y >= h || x <= -int(sprite->w) || y <= -int(sprite->h))
                continue;
            int width = min(int(sprite->w), obj->w > 0 ? obj->w : int(sprite->w));
            int height = min(int(sprite->h), obj->h > 0 ? obj->h : int(sprite->h));
            for (int j = max(0, -y); j < min(height, h - y); ++j)
                for (int i = max(0, -x); i < min(width, w - x); ++i) {
                    size_t off = j * sprite->w + i;
                    auto &target = out.rgba[(j + y) * w + i + x];
                    unsigned weight = alpha ? (alpha->rgba[off] & 255) * opacity / 255 : opacity;
                    target = Pages::mix(target, sprite->rgba[off], weight);
                }
        }
    }
};

struct Renderer : Stage {
    Image frame;
    u32 canvas = 0;
    void clear() {
        if (canvas && makeCurrent())
            deleteTexture(canvas);
        canvas = 0;
        frame = {};
        Stage::clear();
    }
    void scene(const Resources &arc, const Player &p, const Scene &before, float progress, u64 ms,
               u64 oldMs) {
        if (!p.screen.nativePages) {
            Stage::scene(arc, p, before, progress, ms, oldMs);
            return;
        }
        Canvas::render(p, frame, progress);
        Canvas::sprites(p, frame, ms);
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
        if (canvas) {
            glBindTexture(GL_TEXTURE_2D, canvas);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, frame.w, frame.h, GL_RGBA, GL_UNSIGNED_BYTE,
                            frame.rgba.data());
            glBindTexture(GL_TEXTURE_2D, 0);
        } else
#endif
            canvas = uploadTexture(frame.rgba.data(), frame.w, frame.h);
        drawColorRect(0, 0, 1280, 720, 0xff000000);
        drawQuad(canvas, 160, 0, 960, 720, 0xffffffff, false);
    }
};
} // namespace activesoft
