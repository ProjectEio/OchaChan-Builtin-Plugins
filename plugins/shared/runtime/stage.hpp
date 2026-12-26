#pragma once
#include "image.hpp"
#include "scene_state.hpp"

namespace ocha::playback {
struct Offset {
    string prefix;
    int x, y;
};
inline vector<Offset> offsets(const string &config) {
    vector<Offset> result;
    size_t next = 0;
    while (next < config.size() && result.size() < 2048) {
        auto end = config.find('\n', next);
        auto line = config.substr(next, end - next);
        next = end == string::npos ? config.size() : end + 1;
        if (line.starts_with("[EOF]"))
            break;
        if (line.empty() || line.starts_with("//"))
            continue;
        size_t i = line.find(',');
        if (i == string::npos)
            continue;
        int x = 0, y = 0;
        if (sscanf(line.c_str() + i + 1, " %d , %d", &x, &y) != 2)
            continue;
        auto key = lower(line.substr(0, line.find_first_of("*, \t")));
        if (!key.empty())
            result.push_back({key, x, y});
    }
    return result;
}

struct Stage : Screen {
    u32 snapshot = 0;
    bool captured = false;
    void clear() {
        if (snapshot && makeCurrent())
            deleteTexture(snapshot);
        snapshot = 0;
        captured = false;
        Screen::clear();
    }
    vector<Offset> top, face;
    void setup(const Resources &arc) {
        top = offsets(arc.config("top_ofs.cfg"));
        face = offsets(arc.config("face_ofs.cfg"));
    }
    void picture(const Resources &arc, const string &name, float x = 0, float y = 0, float w = 1280,
                 float h = 720) {
        auto t = texture(arc, name);
        if (t.id)
            drawQuad(t.id, x, y, w, h, 0xffffffff, false);
    }
    bool actor(const Resources &arc, const auto &p, const string &spec, bool portrait,
               float offsetX = 0, float offsetY = 0) {
        if (spec.empty())
            return true;
        auto at = spec.find('@');
        string body = spec.substr(0, at);
        auto base = texture(arc, body);
        if (!base.id)
            return false;
        float scale = 1280.f / p.width;
        float x = 640.f - base.w * scale / 2, y = 0;
        if (portrait) {
            scale = 0.95f;
            x = 124.f - base.w * scale / 2;
            y = 508;
            for (auto &f : face)
                if (body.starts_with(f.prefix)) {
                    x = 124.f - f.x * scale;
                    y = 582.f - f.y * scale;
                    break;
                }
#ifdef __ANDROID__
            const u32 rw = renderWidth(), rh = renderHeight();
            glEnable(GL_SCISSOR_TEST);
            glScissor(int((42 + offsetX) * rw / 1280),
                      int((60 - offsetY) * rh / 720), 164 * rw / 1280,
                      160 * rh / 720);
#endif
        } else {
            for (auto &o : top)
                if (body.starts_with(o.prefix)) {
                    x += o.x * scale;
                    y += o.y * scale;
                    break;
                }
        }
        x += offsetX;
        y += offsetY;
        float w = base.w * scale, h = base.h * scale;
        drawQuad(base.id, x, y, w, h, 0xffffffff, false);
        if (at != string::npos) {
            // Body, facial expression and optional accessories share a canvas.
            while (at != string::npos) {
                size_t next = spec.find('@', at + 1);
                auto part = spec.substr(at + 1, next - at - 1);
                for (size_t i = body.rfind('_'); i != string::npos && i > 0;
                     i = body.rfind('_', i - 1)) {
                    auto layer = body.substr(0, i + 1) + part;
                    if (arc.hasImage(layer)) {
                        picture(arc, layer, x, y, w, h);
                        break;
                    }
                }
                at = next;
            }
        }
#ifdef __ANDROID__
        if (portrait)
            glDisable(GL_SCISSOR_TEST);
#endif
        return true;
    }
    static Sprite tween(const Sprite &from, const Sprite &to, float t) {
        Sprite out = to;
        auto mix = [t](float a, float b) { return a + (b - a) * t; };
        out.x = mix(from.x, to.x);
        out.y = mix(from.y, to.y);
        out.scale = mix(from.scale, to.scale);
        out.rotation = mix(from.rotation, to.rotation);
        out.alpha = mix(from.alpha, to.alpha);
        out.offsetX = mix(from.offsetX, to.offsetX);
        out.offsetY = mix(from.offsetY, to.offsetY);
        out.scaleX = mix(from.scaleX, to.scaleX);
        out.scaleY = mix(from.scaleY, to.scaleY);
        out.brightness = mix(from.brightness, to.brightness);
        out.contrast = mix(from.contrast, to.contrast);
        out.saturation = mix(from.saturation, to.saturation);
        if (from.width && to.width) out.width = mix(from.width, to.width);
        if (from.height && to.height) out.height = mix(from.height, to.height);
        out.anchorX = mix(from.anchorX < 0 ? (from.centered ? .5f : 0) : from.anchorX,
                          to.anchorX < 0 ? (to.centered ? .5f : 0) : to.anchorX);
        out.anchorY = mix(from.anchorY < 0 ? (from.centered ? 1.f : 0) : from.anchorY,
                          to.anchorY < 0 ? (to.centered ? 1.f : 0) : to.anchorY);
        return out;
    }
    static Sprite sample(const Scene &state, const Scene &before, int layer, float ms) {
        const auto &target = state.sprites.at(layer);
        if (auto it = state.tracks.find(layer); it != state.tracks.end()) {
            const auto &track = it->second;
            for (size_t i = 1; i < track.size(); ++i) {
                auto &a = track[i - 1], &b = track[i];
                if (b.endMs <= ms || b.endMs == a.endMs) continue;
                float t = clamp((ms - a.endMs) / (b.endMs - a.endMs), 0.f, 1.f);
                if (!b.linear) t = t * t * (3 - 2 * t);
                return tween(a.sprite, b.sprite, t);
            }
            return target;
        }
        if (ms >= state.motionMs || !state.motionMs) return target;
        float t = ms / state.motionMs;
        if (!state.linear) t = t * t * (3 - 2 * t);
        for (const auto *sources : {&state.entrances, &before.sprites}) {
            auto it = sources->find(layer);
            if (it != sources->end() && it->second.file == target.file)
                return tween(it->second, target, t);
        }
        return target;
    }
    void compose(const Resources &arc, const auto &p, const Scene &state, const Scene &before,
                 float ms, u64 elapsed = 0) {
        float dx = 0, dy = 0;
        if (ms < state.shakeMs) {
            float decay = 1 - ms / state.shakeMs;
            dx = state.shakeX * sinf(ms * .064f) * decay;
            dy = state.shakeY * sinf(ms * .082f) * decay;
        }
        drawColorRect(0, 0, 1280, 720, state.clearColor);
        picture(arc, state.background, dx, dy);
        actor(arc, p, state.actor, false);
        const auto &layers = state.overlay;
        size_t start = 0;
        for (int i = 0; i < 16 && start < layers.size(); ++i) {
            auto sep = layers.find('+', start);
            picture(arc, layers.substr(start, sep - start), dx, dy);
            if (sep == string::npos)
                break;
            start = sep + 1;
        }
        vector<pair<int, int>> order;
        order.reserve(state.sprites.size());
        for (const auto &[layer, sp] : state.sprites)
            if (!sp.hidden) order.emplace_back(sp.z == INT32_MIN ? layer : sp.z, layer);
        sort(order.begin(), order.end());
        for (auto [z, layer] : order) {
            Sprite sp = sample(state, before, layer, ms);
            if (sp.alpha <= 0) continue;
            auto tex = texture(arc, sp.file);
            if (!tex.id || !sp.cells || sp.cells > tex.w || sp.cell >= sp.cells)
                continue;
            float w = (sp.width > 0 ? sp.width : float(tex.w) / sp.cells) * sp.scale * sp.scaleX * 1280.f / p.width;
            float h = (sp.height > 0 ? sp.height : float(tex.h)) * sp.scale * sp.scaleY * 720.f / p.height;
            float x = (sp.x + sp.offsetX) * 1280.f / p.width;
            float y = (sp.y + sp.offsetY) * 720.f / p.height;
            x -= w * (sp.anchorX < 0 ? (sp.centered ? .5f : 0) : sp.anchorX);
            y -= h * (sp.anchorY < 0 ? (sp.centered ? 1.f : 0) : sp.anchorY);
            u32 alpha = u32(clamp(sp.alpha, 0.f, 1.f) * 255.f);
            drawQuad(tex.id, x + dx, y + dy, w, h, (alpha << 24) | (sp.tint & 0xffffff), sp.flip,
                     sp.rotation * .01745329252f, sp.flipY, sp.brightness, sp.contrast,
                     sp.saturation, sp.frame(elapsed), sp.cells);
        }
    }

#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
    bool captureScene(const Resources &arc, const auto &p, const Scene &before, u64 previousTime) {
        // Snapshot the entire outgoing composition once. Keep the old actors,
        // overlays and alpha masks together without a GPU-to-CPU readback.
        const u32 rw = renderWidth(), rh = renderHeight();
        if (!captured && u64(rw) * rh <= (8u << 20)) {
            compose(arc, p, before, before, before.duration(), previousTime);
            if (!snapshot)
                glGenTextures(1, &snapshot);
            glBindTexture(GL_TEXTURE_2D, snapshot);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glCopyTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 0, 0, rw, rh, 0);
            captured = snapshot && glGetError() == GL_NO_ERROR;
        }
        return captured;
    }
#endif
    void scene(const Resources &arc, const auto &p, const Scene &before, float progress,
               u64 elapsed = 0, [[maybe_unused]] u64 previousTime = 0) {
        float ms = progress * p.scene.duration();
        float opacity = p.scene.fadeMs ? 1 - min(1.f, ms / p.scene.fadeMs) : 0;
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
        if (opacity > 0)
            captureScene(arc, p, before, previousTime);
#endif
        compose(arc, p, p.scene, before, ms, elapsed);
        if (opacity > 0 && captured)
            drawQuad(snapshot, 0, 0, 1280, 720, (u32(255 * opacity) << 24) | 0xffffff, false, 0,
                     true);
    }
};
} // namespace ocha::playback
