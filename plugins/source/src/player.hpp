#pragma once
#include "runtime/inputs.hpp"
#include "runtime/native_output.hpp"
#include "level.hpp"
#include "package.hpp"

namespace source_engine {
struct Runtime {
    Map map;
    Snapshot state;
    ocha::runtime::Output video;
    static constexpr int width = 320, height = 180;
    bool paused = false;
    unsigned held = 0, advanced = 0;
    int onParse(ocha_session env) {
        string name = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(name.c_str()))
            return OCHA_API_ERROR;
        string root = ocha_data_dir(env), path = root + "/" + name;
        u64 size = fileSize(path);
        if (!size || size > 0xffffffffu)
            return ocha_index_only(env, "Source 地图文件大小无效");
        Entry bsp{path, 0, u32(size)};
        auto ext = lower(name).ends_with(".vpk") ? ".vpk" : ".bsp";
        auto list = ocha_list_files(env, ext);
        char file[1025];
        auto dir = name.substr(0, name.rfind('/') + 1);
        while (ocha_next_path(&list, file, sizeof(file)) > 0)
            if (name != file && string_view(file).starts_with(dir))
                return ocha_index_only(env, "需要单张 VBSP 或独立 VPK");
        if (lower(name).ends_with(".vpk")) {
            ocha::pack::PackedFile member;
            ocha::pack::MountedPack index;
            auto f = ocha::runtime::openBinary(path.c_str(), "rb");
            if (!f)
                return OCHA_API_ERROR;
            bool ok = ocha::pack::readSourceTree(f, size, index, &member);
            fclose(f);
            if (!ok || !member.size)
                return ocha_index_only(env, "需要单个内嵌地图的 VPK，不支持分卷和预加载片段");
            bsp.offset = u32(member.offset);
            bsp.size = u32(member.size);
        }
        map = {};
        if (!map.parse(bsp.read(64u << 20)))
            return ocha_index_only(env, "需要 VBSP 20 静态凸体地图、有效材质和单人出生点");
        ocha_set(env, OCHA_FIELD_RUNTIME, "Source VBSP 20");
        return OCHA_READY;
    }
    void display() {
        if (!video.attached)
            return;
        float a = state.yaw * .01745329252f;
        Point look{cosf(a), sinf(a), 0}, side{look.y, -look.x, 0},
            eye = state.feet + Point{0, 0, 64};
        for (int y = 0; y < height; ++y) {
            auto line = look + Point{0, 0, (height - 2 * y - 1) / float(width)};
            for (int x = 0; x < width; ++x) {
                auto ray = line + side * ((2 * x + 1 - width) / float(width));
                float nearest = 65536;
                u32 value = 0xff000000;
                for (auto &s : map.solids)
                    s.cast(eye, ray, nearest, value);
                video.pixels[y * width + x] = value;
            }
        }
        video.present();
    }
    void trigger(ocha_session env) {
        for (size_t i = 0; i < map.events.size(); ++i) {
            auto &event = map.events[i];
            u64 bit = u64(1) << i;
            if (!(state.fired & bit) && event.inside(state.feet)) {
                state.fired |= bit;
                ocha_notify(env, OCHA_NOTICE_MESSAGE, event.message.c_str());
            }
        }
    }
    void tick(ocha_session env, unsigned buttons, float seconds) {
        auto axis = [&](int pos, int neg) {
            return int((buttons >> pos) & 1) - int((buttons >> neg) & 1);
        };
        state.yaw = fmodf(state.yaw + 150 * seconds * axis(OCHA_ACT_LEFT, OCHA_ACT_RIGHT), 360.f);
        float angle = state.yaw * .01745329252f;
        float distance = 190 * seconds * axis(OCHA_ACT_UP, OCHA_ACT_DOWN);
        Point walk{cosf(angle) * distance, sinf(angle) * distance, 0};
        int steps = max(1, int(ceilf(seconds * 800)));
        float t = seconds / steps;
        auto shift = [&](Point delta) {
            auto pos = state.feet + delta;
            if (!map.free(pos))
                return false;
            state.feet = pos;
            return true;
        };
        Point before = state.feet;
        for (int n = 0; n < steps; ++n) {
            if (distance && !shift(walk * (1.f / steps))) {
                shift({walk.x / steps, 0, 0});
                shift({0, walk.y / steps, 0});
            }
            state.fall = max(-700.f, state.fall - 600 * t);
            if (!shift({0, 0, t * state.fall}))
                state.fall = 0;
            if (!map.free(state.feet + Point{0, 0, -1}) && state.fall < 0)
                state.fall = 0;
            trigger(env);
        }
        if (buttons || state.feet.z != before.z)
            display();
    }
    int onStart(ocha_session env, ocha_event) {
        paused = false;
        state = map.initial;
        held = advanced = 0;
        ocha::runtime::navigationInputs(env);
        ocha_input(env, OCHA_ACT_UP, OCHA_DEV_KEY, "KeyW", "前进");
        ocha_input(env, OCHA_ACT_DOWN, OCHA_DEV_KEY, "KeyS", "后退");
        ocha_ui(env, {ocha_button(OCHA_ACT_LEFT, "左转"), ocha_button(OCHA_ACT_RIGHT, "右转"),
                      ocha_button(OCHA_ACT_UP, "前进"), ocha_button(OCHA_ACT_DOWN, "后退"),
                      ocha_button(OCHA_ACT_CONFIRM, "跳跃"), ocha_button(OCHA_ACT_QSAVE, "快存"),
                      ocha_button(OCHA_ACT_QLOAD, "快读")});
        if (!video.resize(width, height) || !video.attach(env, ocha_window(env), false))
            return -1;
        trigger(env);
        display();
        return ocha_request_frames(env, true);
    }
    int onSurface(ocha_session env, ocha_event e) {
        if (!video.attach(env, e->window, paused))
            return -1;
        display();
        return 0;
    }
    int onFrame(ocha_session env, ocha_event e) {
        if (!paused && e->dt > 0) {
            advanced |= held;
            if (held || state.fall || map.free(state.feet + Point{0, 0, -.05f}))
                tick(env, held, min(e->dt, .1f));
        }
        return 0;
    }
    int onTouch(ocha_session env, ocha_event e) {
        if (!paused) {
            int key = e->x < 360   ? OCHA_ACT_LEFT
                      : e->x > 920 ? OCHA_ACT_RIGHT
                      : e->y > 500 ? OCHA_ACT_DOWN
                                   : OCHA_ACT_UP;
            tick(env, 1u << key, .1f);
        }
        return 0;
    }
    int onInput(ocha_session env, ocha_event e) {
        if (paused)
            return 0;
        int key = e->action;
        if (key >= OCHA_ACT_UP && key <= OCHA_ACT_RIGHT) {
            unsigned bit = 1u << key;
            if (e->phase != OCHA_PHASE_UP)
                held |= bit;
            else {
                if (!(advanced & bit))
                    tick(env, bit, .1f);
                held &= ~bit;
                advanced &= ~bit;
            }
        } else if (e->phase == OCHA_PHASE_UP) {
            if (key == OCHA_ACT_CONFIRM && !map.free(state.feet + Point{0, 0, -1}))
                state.fall = 160;
            else if (key == OCHA_ACT_QSAVE) {
                bool ok = ocha::runtime::writeSaveFile(ocha_save_dir(env), "source", &state,
                                                       sizeof(state));
                ocha_notify(env, OCHA_NOTICE_MESSAGE, ok ? "已保存地图进度" : "存档失败");
            } else if (key == OCHA_ACT_QLOAD) {
                Snapshot save;
                if (ocha::runtime::loadSaveFile(ocha_save_dir(env), "source", &save,
                                                sizeof(save)) &&
                    save.id == map.initial.id && map.free(save.feet) && abs(save.yaw) <= 65536 &&
                    abs(save.fall) <= 700) {
                    state = save;
                    advanced = held = 0;
                    display();
                    ocha_notify(env, OCHA_NOTICE_MESSAGE, "已恢复地图进度");
                } else
                    ocha_notify(env, OCHA_NOTICE_MESSAGE, "未找到此地图的有效存档");
            }
        }
        return 0;
    }
    int onPause(ocha_session env, ocha_event) {
        held = advanced = 0;
        paused = true;
        return ocha_request_frames(env, false);
    }
    int onResume(ocha_session env, ocha_event) {
        paused = false;
        return ocha_request_frames(env, true);
    }
    int onStop(ocha_session env, ocha_event) {
        video.detach();
        return ocha_request_frames(env, false);
    }
};
} // namespace source_engine
