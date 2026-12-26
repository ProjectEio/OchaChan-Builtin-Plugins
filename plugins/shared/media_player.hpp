#pragma once
#include "formats.hpp"
#include "media_api.h"
#include "runtime/native_output.hpp"
#include "runtime/inputs.hpp"
#include <filesystem>
#include <string>

namespace ocha::media {

struct Player {
    static constexpr auto library = "ocha_media";
    runtime::Builtin lib;
    runtime::Output out;
    decltype(&ocha_media_open) open = nullptr;
    decltype(&ocha_media_close) close = nullptr;
    decltype(&ocha_media_next) next = nullptr;
    void *decoder = nullptr;
    OchaMediaFrame current{};
    char path[4096]{};
    const char *format = nullptr;
    double time = 0;
    unsigned audioPos = 0;
    bool paused = false, finished = false;
    ~Player() { stop(); }

    // A movie in a game folder cannot claim the entire game. Only an isolated
    // media file may launch the standalone playback controls.
    static bool standalone(ocha_session env) {
        namespace fs = std::filesystem;
        std::error_code ec;
        std::string root = ocha_data_dir(env);
        fs::recursive_directory_iterator it(fs::path(std::u8string(root.begin(), root.end())), ec);
        unsigned count = 0;
        while (!ec && it != fs::recursive_directory_iterator{}) {
            if (it->is_regular_file(ec) && ++count > 1) return false;
            if (ec) return false;
            it.increment(ec);
        }
        return !ec && count == 1;
    }
    using Validator = bool (*)(const uint8_t *, uint64_t);
    int parse(ocha_session env, const char *demux, Validator validate) {
        const char *entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!runtime::joinPath(path, sizeof(path), ocha_data_dir(env), entry)) return OCHA_INDEX_ONLY;
        FILE *f = runtime::openBinary(path, "rb");
        if (!f) return OCHA_DECLINED;
        uint8_t header[128]{};
        size_t n = fread(header, 1, sizeof(header), f);
        auto size = runtime::seekOffset(f, 0, SEEK_END) ? runtime::tellOffset(f) : 0;
        fclose(f);
        if (n < 16 || !validate(header, size) || !standalone(env)) return ocha_index_game(env);
        if (!ocha_lib_path(env, library)) return ocha_index_only(env, "缺少媒体解码库");
        format = demux;
        ocha_set(env, OCHA_FIELD_RUNTIME, "FFmpeg");
        ocha_set(env, OCHA_FIELD_METADATA, "media/1");
        return OCHA_READY;
    }
    void stop() {
        out.detach();
        if (decoder) close(decoder);
        decoder = nullptr;
    }
    bool restart() {
        if (decoder) close(decoder);
        decoder = open(path, format);
        paused = finished = false;
        time = audioPos = 0;
        out.sampleRate = 48000;
        return decoder && next(decoder, &current) == 1;
    }
    int advance() {
        bool changed = false;
        for (int i = 0; i < 256 && !finished; ++i) {
            if (current.samples) {
                int due = int(std::clamp((time + .045 - current.time) * 48000, 0., double(current.count)));
                if (due > int(audioPos)) {
                    out.audio(current.samples + audioPos * 2, due - audioPos);
                    audioPos = unsigned(due);
                }
                if (audioPos < current.count) break;
                audioPos = 0;
            } else {
                if (current.time > time + .00001) break;
                if (!current.rgba || !out.resize(current.width, current.height)) return -1;
                memcpy(out.pixels.data(), current.rgba, out.pixels.size() * sizeof(uint32_t));
                changed = true;
            }
            int result = next(decoder, &current);
            if (result < 0) return -1;
            finished = result == 0;
        }
        if (changed) out.present(0, false);
        return 0;
    }
    int onStart(ocha_session env, ocha_event) {
        if (!lib.open(env, library) ||
            !lib.bind(open, "ocha_media_open") || !lib.bind(close, "ocha_media_close") ||
            !lib.bind(next, "ocha_media_next") || !restart()) return -1;
        if (!out.attach(env, ocha_window(env), false)) return -1;
        if (current.rgba && advance() < 0) return -1;
        ocha_input(env, OCHA_ACT_CONFIRM, OCHA_DEV_KEY, "Enter", "播放或暂停");
        ocha_input(env, OCHA_ACT_CONFIRM, OCHA_DEV_KEY, "Space", "播放或暂停");
        ocha_input(env, OCHA_ACT_CONFIRM, OCHA_DEV_GAMEPAD, "GamepadA", "播放或暂停");
        ocha_ui(env, {ocha_button(OCHA_ACT_CONFIRM, "播放或暂停"), out.gpu.fillModeControl()});
        return ocha_request_frames(env, !finished);
    }
    int onConfig(ocha_session env, ocha_event e) {
        if (out.gpu.handleFillConfig(e->action, e->value)) {
            ocha_ui(env, {ocha_button(OCHA_ACT_CONFIRM, "播放或暂停"), out.gpu.fillModeControl()});
            out.present(0, false);
        }
        return 0;
    }
    int onStop(ocha_session, ocha_event) { stop(); return 0; }
    int onSurface(ocha_session env, ocha_event e) {
        if (!out.attach(env, e->window, paused)) return -1;
        out.present(0, false);
        return 0;
    }
    int onPause(ocha_session env, ocha_event) {
        paused = true;
        out.stopAudio();
        return ocha_request_frames(env, false);
    }
    int onResume(ocha_session env, ocha_event) {
        paused = false;
        out.startAudio();
        return ocha_request_frames(env, !finished);
    }
    int onInput(ocha_session env, ocha_event e) {
        if (e->action != OCHA_ACT_CONFIRM || e->phase != OCHA_PHASE_UP) return 0;
        return onTouch(env, e);
    }
    int onTouch(ocha_session env, ocha_event e) {
        if (finished) {
            if (!restart()) return -1;
            return onResume(env, e);
        }
        return paused ? onResume(env, e) : onPause(env, e);
    }
    int onFrame(ocha_session env, ocha_event e) {
        if (!paused && !finished) {
            time += std::clamp(double(e->dt), 0., .15);
            if (advance() < 0) return -1;
        }
        return ocha_request_frames(env, !paused && !finished);
    }
};
} // namespace ocha::media
