#pragma once
#include "ocha.h"
#include "gpu_renderer.hpp"
#include "io.hpp"
#include <algorithm>
#include <cstdint>
#include <vector>
#ifdef __ANDROID__
#include <aaudio/AAudio.h>
#endif
namespace ocha::runtime {

// The host resolves a fixed library name in its own native library directory.
class Builtin {
    ocha_session env = nullptr;
    void *handle = nullptr;
public:
    Builtin() = default;
    Builtin(const Builtin &) = delete;
    ~Builtin() { close(); }
    bool open(ocha_session session, const char *name) {
        close();
        env = session;
        handle = ocha_lib_open(env, name);
        return handle != nullptr;
    }
    template<typename Fn> bool bind(Fn &fn, const char *symbol) {
        fn = reinterpret_cast<Fn>(ocha_lib_sym(env, handle, symbol));
        return fn != nullptr;
    }
    void close() {
        if (handle) ocha_lib_close(env, handle);
        handle = nullptr;
        env = nullptr;
    }
};

struct Output {
    GpuRenderer gpu;
    unsigned texture = 0, texWidth = 0, texHeight = 0;
    unsigned width = 0, height = 0;
    std::vector<uint32_t> pixels;
    bool attached = false;
    int sampleRate = 0;
#ifdef __ANDROID__
    AAudioStream *sound = nullptr;
#endif

    ~Output() { detach(); }
    void stopAudio() {
#ifdef __ANDROID__
        if (!sound) return;
        AAudioStream_requestStop(sound);
        AAudioStream_close(sound);
        sound = nullptr;
#endif
    }
    void startAudio() {
#ifdef __ANDROID__
        if (!attached || sound || sampleRate < 8000 || sampleRate > 192000) return;
        AAudioStreamBuilder *b = nullptr;
        if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return;
        AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
        AAudioStreamBuilder_setChannelCount(b, 2);
        AAudioStreamBuilder_setSampleRate(b, sampleRate);
        AAudioStreamBuilder_setBufferCapacityInFrames(b, sampleRate / 8);
        auto result = AAudioStreamBuilder_openStream(b, &sound);
        AAudioStreamBuilder_delete(b);
        if (result != AAUDIO_OK) sound = nullptr;
        if (sound && AAudioStream_requestStart(sound) != AAUDIO_OK) stopAudio();
#endif
    }
    void audio([[maybe_unused]] const int16_t *pcm, [[maybe_unused]] size_t frames) {
#ifdef __ANDROID__
        if (sound && pcm && frames && frames <= 192000 &&
            AAudioStream_write(sound, pcm, static_cast<int32_t>(frames), 0) < 0) stopAudio();
#endif
    }
    void detach() {
        stopAudio();
        if (texture && gpu.makeCurrent()) gpu.deleteTexture(texture);
        texture = 0;
        attached = false;
        gpu.destroy();
    }
    bool attach(ocha_session env, void *window, bool paused) {
        detach();
        if (!window) return true;
        attached = gpu.attachWindow(window, ocha_view_width(env), ocha_view_height(env));
        if (!paused) startAudio();
        return attached;
    }
    bool resize(unsigned w, unsigned h) {
        if (!w || !h || w > 8192 || h > 8192 || w * h > 16777216) return false;
        width = w;
        height = h;
        pixels.resize(size_t(w) * h);
        return true;
    }
    void present(float aspect = 0, [[maybe_unused]] bool nearest = true) {
        if (!attached || pixels.empty() || !gpu.beginFrame()) return;
        if (texture && (texWidth != width || texHeight != height)) {
            gpu.deleteTexture(texture);
            texture = 0;
        }
        if (!texture) {
            texture = gpu.uploadTexture(pixels.data(), width, height);
            texWidth = width;
            texHeight = height;
#ifdef __ANDROID__
            if (nearest) {
                glBindTexture(GL_TEXTURE_2D, texture);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            }
        } else {
            glBindTexture(GL_TEXTURE_2D, texture);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
#endif
        }
        if (!(aspect > 0 && aspect < 32)) aspect = float(width) / height;
        float w = std::min(1280.f, 720.f * aspect), h = w / aspect;
        gpu.drawQuad(texture, (1280 - w) / 2, (720 - h) / 2, w, h, 0xffffffff, false);
        gpu.endFrame();
    }
};
} // namespace ocha::runtime
