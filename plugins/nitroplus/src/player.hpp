#pragma once
#include "runtime/native_output.hpp"
#include "script.hpp"

namespace nitroplus {
struct Runtime {
    Program scripts;
    Machine vm;
    ocha::runtime::Output out;
    bool paused = false;
    int onParse(ocha_session env) {
        auto boot = string(ocha_get(env, OCHA_FIELD_ENTRY));
        if (!ocha_valid_path(boot.c_str()) || !lower(boot).ends_with(".nss"))
            return ocha_index_only(env, "NPA 与 NPK 不能直接启动，当前支持独立 NSS 工程");
        auto root = boot.substr(0, boot.rfind('/') + 1);
        if (lower(root).ends_with("nss/"))
            root.resize(root.size() - 4);
        scripts = {};
        string path = ocha_data_dir(env);
        auto list = ocha_list_files(env, ".nss");
        char name[1025];
        while (ocha_next_path(&list, name, sizeof(name)) > 0) {
            if (!ocha_valid_path(name) || !string_view(name).starts_with(root))
                continue;
            string full = path + "/" + name;
            auto n = fileSize(full);
            if (n && n <= 1u << 20 &&
                !scripts.files.emplace(resourceName(name + root.size()), Entry{full, 0, u32(n)})
                     .second)
                return ocha_index_only(env, "NSS 模块重名");
        }
        if (!scripts.compile(resourceName(boot.substr(root.size()))))
            return ocha_index_only(env, scripts.error.c_str());
        Machine test;
        unsigned limit = 20000;
        if (!test.start(scripts) || test.state == Machine::Done || !test.validate(limit))
            return ocha_index_only(env, test.error.empty() ? "NSS 主章节没有交互或执行超限"
                                                           : test.error.c_str());
        ocha_set(env, OCHA_FIELD_RUNTIME, "Nitroplus NSS");
        return OCHA_READY;
    }
    int draw(ocha_session env) {
        fill(out.pixels.begin(), out.pixels.end(), 0xff000000);
        for (auto layer : vm.layers()) {
            auto b = layer.bounds;
            unsigned alpha = unsigned(lround(layer.opacity * 255));
            for (int y = b.y; y < b.y + b.h; ++y) {
                auto p = out.pixels.data() + size_t(y) * 1280 + b.x;
                if (alpha == 255)
                    fill_n(p, b.w, layer.rgb | 0xff000000);
                else
                    for (int x = 0; x < b.w; ++x) {
                        u32 rgb = 0xff000000;
                        for (int k = 0; k < 24; k += 8) {
                            u32 src = (layer.rgb >> k) & 255, dst = (p[x] >> k) & 255;
                            rgb |= ((src * alpha + dst * (255 - alpha) + 127) / 255) << k;
                        }
                        p[x] = rgb;
                    }
            }
        }
        out.present();
        if (vm.state == Machine::Done)
            ocha_notify(env, OCHA_NOTICE_MESSAGE, "章节已结束");
        return ocha_request_frames(env, !paused && vm.state == Machine::Animating);
    }
    int onStart(ocha_session env, ocha_event) {
        paused = false;
        vm = {};
        ocha_input(env, 1, OCHA_DEV_KEY, "Enter", "Enter");
        ocha_input(env, 2, OCHA_DEV_KEY, "ArrowUp", "ArrowUp");
        ocha_input(env, 3, OCHA_DEV_KEY, "ArrowDown", "ArrowDown");
        if (!vm.start(scripts) || !out.resize(1280, 720) ||
            !out.attach(env, ocha_window(env), false))
            return -1;
        return draw(env);
    }
    int onSurface(ocha_session env, ocha_event e) {
        if (!out.attach(env, e->window, paused))
            return -1;
        if (e->window)
            out.present();
        return 0;
    }
    int onFrame(ocha_session env, ocha_event e) {
        if (paused || vm.state != Machine::Animating)
            return 0;
        if (!vm.advance(clamp(e->dt, 0.f, .25f) * 1000.f))
            return -1;
        return draw(env);
    }
    int onInput(ocha_session env, ocha_event e) {
        if (paused || e->phase != OCHA_PHASE_UP)
            return 0;
        if (e->action == 1) {
            if (!vm.confirm(max(0, vm.focus)))
                return 0;
        } else if (vm.state == Machine::Selecting) {
            auto n = int(vm.selection->args.size());
            vm.focus = (max(vm.focus, 0) + (e->action == 2 ? n - 1 : 1)) % n;
        } else
            return 0;
        return draw(env);
    }
    int onDown(ocha_session env, ocha_event e) {
        if (paused || vm.state != Machine::Selecting)
            return 0;
        vm.focus = vm.hit(e->x, e->y);
        return draw(env);
    }
    int onTouch(ocha_session env, ocha_event e) {
        if (paused)
            return 0;
        auto pick = vm.hit(e->x, e->y);
        if (!vm.confirm(pick)) {
            if (vm.focus < 0)
                return 0;
            vm.focus = -1;
        }
        return draw(env);
    }
    int onCancel(ocha_session env, ocha_event) {
        vm.focus = -1;
        return draw(env);
    }
    int onPause(ocha_session env, ocha_event) {
        paused = true;
        return ocha_request_frames(env, false);
    }
    int onResume(ocha_session env, ocha_event) {
        paused = false;
        return ocha_request_frames(env, vm.state == Machine::Animating);
    }
    int onStop(ocha_session env, ocha_event) {
        out.detach();
        return ocha_request_frames(env, false);
    }
};
} // namespace nitroplus
