#pragma once
#include "script.hpp"
#include "pixel_pass.hpp"
#include "glyphs.hpp"
#include "../../shared/runtime/stage.hpp"

namespace ocha::majiro {
// Render from the VM's pages only. Cropped / off-screen pages are materialized
// on demand in the current GL context and never kept in a save or script frame.
struct Display : Stage {
    struct Tile {
        u32 id = 0;
        bool flip = false;
    };
    struct CacheEntry {
        weak_ptr<const Paper> source;
        Box clip;
        u32 texture;
        unsigned used;
    };
    PixelPass effects;
    Glyphs glyphs;
    vector<CacheEntry> cache;
    u64 texels = 0;
    void clear() {
        if (makeCurrent()) {
            effects.clear();
            for (auto &entry : cache)
                deleteTexture(entry.texture);
        } else
            effects.program = 0;
        cache.clear();
        texels = 0;
        Stage::clear();
    }
    void trim(u64 amount) {
        while (!cache.empty() && (texels + amount > (16u << 20) || cache.size() >= 96)) {
            auto it = min_element(cache.begin(), cache.end(), [](auto &a, auto &b) {
                if (a.source.expired() != b.source.expired())
                    return a.source.expired();
                return a.used < b.used;
            });
            texels -= u64(it->clip.w) * it->clip.h;
            deleteTexture(it->texture);
            cache.erase(it);
        }
    }
    template <class Draw> u32 renderPage(int w, int h, Draw draw) {
        if (w <= 0 || h <= 0 || u64(w) * h > (8u << 20))
            return 0;
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
        GLint before = 0, viewport[4];
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &before);
        glGetIntegerv(GL_VIEWPORT, viewport);
        GLuint tex = 0, fb = 0;
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glGenFramebuffers(1, &fb);
        glBindFramebuffer(GL_FRAMEBUFFER, fb);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        bool ok = fb && tex && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        if (ok) {
            glViewport(0, 0, w, h);
            glClearColor(0, 0, 0, 0);
            glClear(GL_COLOR_BUFFER_BIT);
            draw();
            glClearColor(0, 0, 0, 1);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, GLuint(before));
        glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        glDeleteFramebuffers(1, &fb);
        if (!ok) {
            deleteTexture(tex);
            return 0;
        }
        return tex;
#else
        draw();
        return nextTex_++;
#endif
    }
    bool incomplete = false;
    Tile raster(const Archive &arc, const Player &p, const Slice &part, int depth) {
        auto &src = part.source;
        const auto &b = part.clip;
        if (!src || depth > 32 || !b.valid() || u64(b.w) * b.h > (8u << 20)) {
            incomplete = true;
            return {};
        }
        bool full = b.full(src->w, src->h);
        if (full && !src->mask && src->blits.empty() && !src->file.empty()) {
            auto t = texture(arc, src->file);
            if (!t.id)
                incomplete = true;
            return {t.id, false};
        }
        if (full && !src->mask && !src->alphaOf && src->blits.size() == 1) {
            auto &op = src->blits.front();
            if (op.dest.full(src->w, src->h) && op.image.source && !op.alphaOnly && !op.lookup &&
                op.tone < 0 && !op.block && !op.blend &&
                (op.replace || src->alpha || !op.image.source->alpha) && op.opacity == 1 &&
                !op.rotation && !op.flipX && !op.flipY)
                return raster(arc, p, op.image, depth + 1);
        }
        for (auto &entry : cache) {
            auto &r = entry.clip;
            if (entry.source.lock() == src && r.x == b.x && r.y == b.y && r.w == b.w &&
                r.h == b.h) {
                entry.used = frameCount;
                return {entry.texture, true};
            }
        }
        u32 id = renderPage(b.w, b.h, [&] {
            float sx = 1280.f / b.w, sy = 720.f / b.h;
            if (!full) {
                Tile whole = raster(arc, p, {src, {0, 0, src->w, src->h}}, depth + 1);
                drawQuad(whole.id, -b.x * sx, -b.y * sy, src->w * sx, src->h * sy, 0xffffffff,
                         false, 0, whole.flip);
                return;
            }
            if (auto &base = src->alphaOf) {
                auto tile = raster(arc, p, {base, {0, 0, base->w, base->h}}, depth + 1);
                if (!effects.draw(*this, PixelPass::Extract, tile.id, tile.flip))
                    incomplete = true;
            } else if (src->screen)
                compose(arc, p, *src->screen, depth + 1);
            else if (!src->file.empty())
                picture(arc, src->file);
            else if (!src->alpha)
                drawColorRect(0, 0, 1280, 720, 0xff000000);
            for (auto &op : src->blits)
                paint(arc, p, op, sx, sy, depth + 1);
            if (auto &mask = src->mask) {
                auto tile = raster(arc, p, {mask, {0, 0, mask->w, mask->h}}, depth + 1);
                if (!effects.draw(*this, PixelPass::Apply, tile.id, tile.flip))
                    incomplete = true;
            }
        });
        if (!id) {
            incomplete = true;
            return {};
        }
        u64 size = u64(b.w) * b.h;
        trim(size);
        cache.push_back({src, b, id, frameCount});
        texels += size;
        return {id, true};
    }

    template <class Draw> void blend(int mode, bool replace, Draw draw) {
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
        if (replace)
            glBlendFunc(GL_ONE, GL_ZERO);
        else if (mode == 1)
            glBlendFunc(GL_ONE, GL_ONE);
        else if (mode == 3)
            glBlendFuncSeparate(GL_DST_COLOR, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        else if (mode == 4)
            glBlendEquation(GL_MAX);
        draw();
        if (!replace && mode == 4)
            glBlendEquation(GL_FUNC_ADD);
        else if (replace || mode == 1 || mode == 3)
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
#else
        (void)mode;
        (void)replace;
        draw();
#endif
    }
    void paint(const Archive &arc, const Player &p, const Blit &op, float sx, float sy, int depth) {
        auto &to = op.dest;
        float x = to.x * sx, y = to.y * sy, w = to.w * sx, h = to.h * sy;
        if (op.caption) {
            if (!glyphs.paint(*this, arc, *op.caption, to.w, x, y, w, h))
                incomplete = true;
            return;
        }
        if (!op.image.source) {
            u32 c = op.color;
            if (op.alphaOnly) {
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
                glBlendFunc(GL_ZERO, GL_SRC_ALPHA);
                drawQuad(whiteTex, x, y, w, h, ((255u - (c & 255u)) << 24) | 0xffffff, false);
                glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
#endif
            } else
                blend(op.blend, false, [&] {
                    drawColorRect(x, y, w, h,
                                  (c & 0xff00ff00u) | ((c & 255u) << 16) | ((c >> 16) & 255u));
                });
            return;
        }
        Tile t = raster(arc, p, op.image, depth);
        if (op.tone >= 0 || op.block > 1) {
            blend(0, true, [&] {
                bool ok = op.tone >= 0 ? effects.draw(*this, PixelPass::Tone, t.id, t.flip, x, y, w,
                                                      h, op.tone / 256.f, op.low, op.high)
                                       : effects.draw(*this, PixelPass::Mosaic, t.id, t.flip, x, y,
                                                      w, h, float(op.block), 0, 0, 0, op.seed);
                if (!ok)
                    incomplete = true;
            });
            return;
        }
        if (op.lookup) {
            array<u32, 256> colors;
            for (size_t i = 0; i < colors.size(); ++i)
                colors[i] = 0xff000000u | ((*op.lookup)[i] * 0x010101u);
            u32 table = uploadTexture(colors.data(), 256, 1);
            if (!table ||
                !effects.draw(*this, PixelPass::Lookup, t.id, t.flip, x, y, w, h, 1, 0, 0, table))
                incomplete = true;
            if (table)
                deleteTexture(table);
            return;
        }
        u32 opacity = u32(lroundf(255 * clamp(op.opacity, 0.f, 1.f)));
        if (op.alphaOnly) {
            if (!effects.draw(*this, PixelPass::Apply, t.id, t.flip, x, y, w, h))
                incomplete = true;
            return;
        }
        blend(op.blend, op.replace, [&] {
            drawQuad(t.id, x, y, w, h, (opacity << 24) | 0xffffff, op.flipX,
                     op.rotation * .01745329252f, t.flip != op.flipY);
        });
    }
    void compose(const Archive &arc, const Player &p, const Picture &state, int depth = 0) {
        if (depth > 32) {
            incomplete = true;
            return;
        }
        drawColorRect(0, 0, 1280, 720, state.clearColor);
        float sx = 1280.f / p.width, sy = 720.f / p.height;
        auto &back = state.plane(Plane::Background);
        auto base = texture(arc, state.background);
        if (!base.id && !state.background.empty() && !back.hidden)
            incomplete = true;
        if (base.id && !back.hidden)
            drawQuad(base.id, back.x * sx, back.y * sy, 1280, 720,
                     (u32(lroundf(255 * back.alpha)) << 24) | 0xffffffu, false);
        if (!actor(arc, p, state.actor, false, state.actorX * sx, state.actorY * sy))
            incomplete = true;
        auto &layers = state.overlay;
        size_t start = 0;
        for (int i = 0; i < 16 && start < layers.size(); ++i) {
            size_t pos = layers.find('+', start);
            auto t = texture(arc, layers.substr(start, pos - start));
            if (!t.id)
                incomplete = true;
            else
                drawQuad(t.id, 0, 0, 1280, 720, 0xffffffff, false);
            if (pos == string::npos)
                break;
            start = pos + 1;
        }
        for (const auto &op : state.paint)
            paint(arc, p, op, sx, sy, depth + 1);
        vector<pair<int, int>> order;
        for (const auto &[slot, sp] : state.sprites)
            if (!sp.hidden && sp.alpha > 0)
                order.emplace_back(sp.z, slot);
        sort(order.begin(), order.end());
        for (auto [z, slot] : order) {
            auto v = state.tiles.find(slot);
            if (v == state.tiles.end()) {
                incomplete = true;
                continue;
            }
            auto &part = v->second;
            auto &sp = state.sprites.at(slot);
            float w = part.clip.w * sx * sp.scaleX, h = part.clip.h * sy * sp.scaleY;
            float x = sp.x * sx - max(sp.anchorX, 0.f) * w,
                  y = sp.y * sy - max(sp.anchorY, 0.f) * h;
            if (sp.rotation == 0 && (x + w <= 0 || y + h <= 0 || x >= 1280 || y >= 720))
                continue;
            auto tex = raster(arc, p, part, depth + 1);
            u32 opacity = u32(lroundf(255 * clamp(sp.alpha, 0.f, 1.f)));
            blend(part.source ? part.source->blend : 0, false, [&] {
                drawQuad(tex.id, x, y, w, h, (opacity << 24) | 0xffffff, sp.flip,
                         sp.rotation * .01745329252f, tex.flip != sp.flipY, sp.brightness,
                         sp.contrast, sp.saturation);
            });
        }
    }

    void scene(const Archive &arc, const Player &p, const Picture &before, float progress, u64 = 0,
               u64 = 0) {
        incomplete = false;
        float ms = progress * p.scene.duration();
        float opacity = p.scene.fadeMs ? 1 - min(1.f, ms / p.scene.fadeMs) : 0;
        if (opacity > 0 && !captured) {
            if (snapshot)
                deleteTexture(snapshot);
            snapshot = renderPage(int(surfaceW), int(surfaceH), [&] { compose(arc, p, before); });
            captured = snapshot != 0;
            if (!captured)
                incomplete = true;
        }
        compose(arc, p, p.scene);
        if (opacity > 0 && captured)
            drawQuad(snapshot, 0, 0, 1280, 720, (u32(opacity * 255) << 24) | 0xffffff, false, 0,
                     true);
    }
};
} // namespace ocha::majiro
