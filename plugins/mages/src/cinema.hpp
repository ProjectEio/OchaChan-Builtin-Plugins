#pragma once
#include "media_api.h"
#include "runtime/stage.hpp"
#include "runtime/native_output.hpp"

namespace ocha::mages {
using namespace playback;
struct Cinema {
    runtime::Builtin library;
    runtime::Output audio;
    decltype(&ocha_media_open) open = nullptr;
    decltype(&ocha_media_next) next = nullptr;
    decltype(&ocha_media_close) close = nullptr;
    void *stream = nullptr;
    OchaMediaFrame frame{};
    double clock = 0;
    u32 texture = 0, width = 0, height = 0, offset = 0;
    bool paused = false, finished = false;
    string route;
    u32 volume = 5;
    vector<int16_t> scaled;
    void writePcm(const int16_t *data, u32 frames) {
        if (volume >= 5) {
            audio.audio(data, frames);
            return;
        }
        if (frames > 192000)
            return;
        scaled.resize(size_t(frames) * 2);
        for (size_t i = 0; i < scaled.size(); ++i)
            scaled[i] = int16_t(int(data[i]) * int(volume) / 5);
        audio.audio(scaled.data(), frames);
    }

    bool load(ocha_session host) {
#ifdef _WIN32
        constexpr auto file = "/mages_media.dll";
#else
        constexpr auto file = "/libmages_media.so";
#endif
        string dir = ocha_plugin_dir(host);
        return !dir.empty() && library.open(host, (dir + file).c_str()) &&
               library.bind(open, "ocha_media_open") && library.bind(next, "ocha_media_next") &&
               library.bind(close, "ocha_media_close");
    }
    void release(Stage &stage) {
        if (texture && stage.makeCurrent())
            stage.deleteTexture(texture);
        texture = 0;
    }
    void stop(Stage &stage) {
        release(stage);
        if (stream)
            close(stream);
        stream = nullptr;
        route.clear();
        audio.stopAudio();
        paused = finished = false;
        offset = 0;
        clock = 0;
    }
    void pause(bool value) {
        paused = value;
        if (value)
            audio.stopAudio();
    }

    // Render on the game's EGL surface. The audio and video clocks both start
    // at zero for each clip, including consecutive prologue reels.
    bool show(Stage &stage, const string &path, float dt, bool layer = false, bool repeat = false,
              float left = 0) {
        if (path.empty() || !open || !next || !close)
            return false;
        if (finished && !paused && route == path) {
            if (!layer)
                return false;
            if (repeat || !texture)
                stop(stage);
            else {
                stage.drawQuad(texture, 0, 0, 1280, 720, 0xffffffff, false);
                return true;
            }
        }
        if (!stage.ready)
            return true;
        if (route != path) {
            stop(stage);
            stream = open(path.c_str(), "bink");
            if (!stream || next(stream, &frame) != 1)
                return false;
            route = path;
            audio.attached = true;
            audio.sampleRate = 48000;
        } else if (!paused && isfinite(dt))
            clock += clamp(dt, 0.f, .15f);
        if (!layer && !stage.beginFrame())
            return true;
        for (int i = 0; i < 40 && !paused; ++i) {
            if (frame.samples) {
                unsigned due =
                    unsigned(clamp((clock + .06 - frame.time) * 48000., 0., double(frame.count)));
                if (due > offset) {
                    audio.startAudio();
                    writePcm(frame.samples + offset * 2, due - offset);
                    offset = due;
                }
                if (offset < frame.count)
                    break;
                offset = 0;
            } else {
                if (frame.time > clock + .0001)
                    break;
                if (!frame.rgba || !frame.width || !frame.height || frame.width > 4096 ||
                    frame.height > 2160) {
                    if (!layer)
                        stage.endFrame();
                    return false;
                }
                if (!texture || width != frame.width || height != frame.height) {
                    if (texture)
                        stage.deleteTexture(texture);
                    width = frame.width;
                    height = frame.height;
                    texture = stage.uploadTexture(frame.rgba, width, height);
                    if (!texture) {
                        if (!layer)
                            stage.endFrame();
                        return false;
                    }
                } else {
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
                    glBindTexture(GL_TEXTURE_2D, texture);
                    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA,
                                    GL_UNSIGNED_BYTE, frame.rgba);
#endif
                }
            }
            if (next(stream, &frame) != 1) {
                finished = true;
                break;
            }
        }
        if (texture)
            stage.drawQuad(texture, left, 0, 1280, 720, 0xffffffff, false);
        if (!layer)
            stage.endFrame();
        return true;
    }
};
} // namespace ocha::mages
