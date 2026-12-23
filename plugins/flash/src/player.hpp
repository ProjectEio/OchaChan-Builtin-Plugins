#pragma once
#include "movie.hpp"
#include "runtime/resources.hpp"
#include "web.hpp"
#include "runtime/inputs.hpp"
#include "runtime/native_output.hpp"

namespace flash {
struct Runtime {
    Movie movie;
    Output out;
    double elapsed = 0;
    bool paused = false;
    int onParse(ocha_session env) {
        string entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_DECLINED;
        string full = string(ocha_data_dir(env)) + "/" + entry;
        if (!strcmp(ocha_get(env, OCHA_FIELD_STAGE), "page")) {
            auto html = ocha::web::readText(full, 16u << 20);
            auto root = full.substr(0, full.rfind('/') + 1);
            return ocha::web::ruffle(root, html, ocha::web::asciiLower(html)) ? OCHA_READY
                                                                              : OCHA_DECLINED;
        }
        auto file = ocha::playback::Entry{full, 0, 0};
        auto size = ocha::playback::fileSize(full);
        if (!size || size > (32u << 20))
            return ocha_index_only(env, "SWF 文件为空或过大");
        file.size = u32(size);
        movie = {};
        if (!movie.load(file.read()) || !out.resize(movie.width, movie.height) ||
            !movie.render(out.pixels.data()))
            return ocha_index_only(env, "当前原生播放器支持含按钮和时间轴动作的部分 AVM1 矢量游戏");
        ocha_set(env, OCHA_FIELD_RUNTIME, "Flash AVM1");
        return OCHA_READY;
    }
    int present(ocha_session env) {
        if (!movie.render(out.pixels.data()))
            return -1;
        out.present(0, false);
        return ocha_request_frames(env, !paused && movie.playing);
    }
    int onStart(ocha_session env, ocha_event) {
        elapsed = 0;
        paused = false;
        ocha_input(env, OCHA_ACT_CONFIRM, OCHA_DEV_KEY, "Enter", "确认");
        if (!out.attach(env, ocha_window(env), false))
            return -1;
        return present(env);
    }
    int onSurface(ocha_session env, ocha_event e) {
        if (!out.attach(env, e->window, paused))
            return -1;
        if (e->window)
            out.present(0, false);
        return 0;
    }
    int onStop(ocha_session env, ocha_event) {
        out.detach();
        return ocha_request_frames(env, false);
    }
    int onPause(ocha_session env, ocha_event) {
        movie.pressed = -1;
        paused = true;
        return ocha_request_frames(env, false);
    }
    int onResume(ocha_session env, ocha_event) {
        paused = false;
        return present(env);
    }
    int onFrame(ocha_session env, ocha_event e) {
        if (paused || !movie.playing)
            return 0;
        elapsed += std::clamp(double(e->dt), 0., 0.25) * movie.fps;
        if (elapsed < 1)
            return 0;
        while (elapsed >= 1 && movie.playing) {
            elapsed -= 1;
            if (!movie.go((movie.frame + 1) % int(movie.frames.size())))
                return -1;
        }
        return present(env);
    }
    int hit(ocha_event e) const {
        double scale = std::min(1280. / movie.width, 720. / movie.height);
        double x = (e->x - 640.) / scale + movie.width * .5,
               y = (e->y - 360.) / scale + movie.height * .5;
        if (!(x >= 0 && y >= 0 && x < movie.width && y < movie.height))
            return -1;
        return movie.hit(int(x), int(y));
    }
    int onDown(ocha_session env, ocha_event e) {
        if (paused)
            return 0;
        movie.pressed = hit(e);
        if (movie.pressed < 0)
            return 0;
        if (!movie.fire(movie.pressed, 4))
            return -1;
        return present(env);
    }
    int onCancel(ocha_session env, ocha_event) {
        movie.pressed = -1;
        return present(env);
    }
    int onTouch(ocha_session env, ocha_event e) {
        int button = movie.pressed;
        movie.pressed = -1;
        if (paused || button < 0)
            return 0;
        if (button == hit(e) && !movie.fire(button, 8))
            return -1;
        return present(env);
    }
    int onInput(ocha_session env, ocha_event e) {
        if (paused || e->phase != OCHA_PHASE_UP || e->action != OCHA_ACT_CONFIRM)
            return 0;
        if (!movie.fire(-1, 13))
            return -1;
        return present(env);
    }
};
} // namespace flash
