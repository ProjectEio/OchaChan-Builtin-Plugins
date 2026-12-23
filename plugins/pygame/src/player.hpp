#pragma once
#include "machine.hpp"
#include "web.hpp"

namespace pygame {
struct Runtime : Machine {
    double elapsed = 0;
    bool paused = false;
    int touchKey = 0;
    int onParse(ocha_session env) {
        string entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        string path = string(ocha_data_dir(env)) + "/" + entry;
        if (!strcmp(ocha_get(env, OCHA_FIELD_STAGE), "page")) {
            auto html = ocha::web::readText(path, 16u << 20);
            auto dir = path.substr(0, path.rfind('/') + 1);
            return ocha::web::pygbag(dir, html, ocha::web::asciiLower(html)) ? OCHA_READY
                                                                             : OCHA_DECLINED;
        }
        auto source = ocha::web::readText(path, 256u << 10);
        if (source.empty())
            return ocha_index_only(env, "Pygame 源文件为空、过大或无法读取");
        if (!open(source))
            return ocha_index_only(env, ("Pygame " + error).c_str());
        ocha_set(env, OCHA_FIELD_RUNTIME, "Pygame");
        return OCHA_READY;
    }
    int onStart(ocha_session env, ocha_event) {
        for (auto [id, code] : {pair{leftKey, "ArrowLeft"},
                                {rightKey, "ArrowRight"},
                                {upKey, "ArrowUp"},
                                {downKey, "ArrowDown"},
                                {32, "Space"},
                                {13, "Enter"},
                                {'w', "KeyW"},
                                {'a', "KeyA"},
                                {'s', "KeyS"},
                                {'d', "KeyD"}})
            ocha_input(env, id, OCHA_DEV_KEY, code, code);
        if (!out.attach(env, ocha_window(env), false))
            return -1;
        out.present();
        return ocha_request_frames(env, true);
    }
    int onSurface(ocha_session env, ocha_event e) {
        if (!out.attach(env, e->window, paused))
            return -1;
        if (e->window)
            out.present();
        return 0;
    }
    int onFrame(ocha_session env, ocha_event e) {
        if (paused || stopped)
            return 0;
        elapsed += clamp(double(e->dt), 0., .25);
        int steps = 0;
        while (!stopped && elapsed + 1e-8 >= 1. / fps && steps < 8) {
            elapsed -= 1. / fps;
            if (!step()) {
                ocha_set(env, OCHA_FIELD_REASON, error.c_str());
                return -1;
            }
            ++steps;
        }
        if (steps >= 8)
            elapsed = fmod(elapsed, 1. / fps);
        if (steps)
            out.present();
        return ocha_request_frames(env, !stopped);
    }
    int onInput(ocha_session, ocha_event e) {
        if (!paused)
            key(e->action, e->phase == OCHA_PHASE_DOWN);
        return 0;
    }
    int onDown(ocha_session, ocha_event e) {
        if (paused)
            return 0;
        auto x = (e->x - 640) / 640, y = (e->y - 360) / 360;
        int k = abs(x) > abs(y) ? (x < 0 ? leftKey : rightKey) : (y < 0 ? upKey : downKey);
        if (touchKey != k) {
            key(touchKey, false);
            key(k, true);
            touchKey = k;
        }
        return 0;
    }
    int onTouch(ocha_session, ocha_event) {
        key(touchKey, false);
        touchKey = 0;
        return 0;
    }
    int onCancel(ocha_session env, ocha_event e) { return onTouch(env, e); }
    int onPause(ocha_session env, ocha_event) {
        paused = true;
        touchKey = 0;
        for (int k : unordered_set<int>(pressed))
            key(k, false);
        return ocha_request_frames(env, false);
    }
    int onResume(ocha_session env, ocha_event) {
        paused = false;
        elapsed = 0;
        return ocha_request_frames(env, !stopped);
    }
    int onStop(ocha_session env, ocha_event) {
        out.detach();
        return ocha_request_frames(env, false);
    }
};
} // namespace pygame
