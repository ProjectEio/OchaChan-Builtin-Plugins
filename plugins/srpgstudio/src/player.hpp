#pragma once
#include "machine.hpp"
#include "runtime/native_output.hpp"
#include <memory>
#include <cmath>

namespace srpgstudio {
// Run-length encode the 60 Hz input stream. The script heap is never serialized.
struct Recording {
    struct Run {
        Controls input;
        u32 ticks = 0;
    };
    u32 format = 0x31505253, fingerprint = 0, count = 0, total = 0;
    array<Run, 8192> runs{};
    static constexpr unsigned limit = 60 * 60 * 60 * 2;
    void record(Controls input) {
        if (total > limit)
            return;
        if (++total > limit)
            return;
        if (!count || runs[count - 1].input != input) {
            if (count == runs.size()) {
                total = limit + 1;
                return;
            }
            runs[count++].input = input;
        }
        ++runs[count - 1].ticks;
    }
    bool valid(u32 id) const {
        if (format != 0x31505253 || id != fingerprint || total > limit || count > runs.size())
            return false;
        u32 left = total;
        for (u32 i = 0; i < count; ++i) {
            const auto &r = runs[i];
            if (!r.ticks || r.ticks > left || r.input.x >= Machine::width ||
                r.input.y >= Machine::height)
                return false;
            left -= r.ticks;
        }
        return !left;
    }
};
struct Runtime {
    Project project;
    unique_ptr<Machine> vm;
    unique_ptr<Recording> recording;
    ocha::runtime::Output out;
    bool paused = false, failed = false;
    Controls input;
    double elapsed = 0;
    int onParse(ocha_session env) {
        vm.reset();
        project = {};
        if (auto reason = project.load(env))
            return ocha_index_only(env, reason);
        vm = make_unique<Machine>();
        if (!vm->start(project)) {
            string reason = "无法执行 SRPG Studio 标题场景";
            if (!vm->error.empty())
                reason += " " + vm->error;
            else
                reason += "，需要可绘制且可持续运行的独立脚本";
            vm.reset();
            return ocha_index_only(env, reason.c_str());
        }
        ocha_set(env, OCHA_FIELD_RUNTIME, "SRPG Studio ScriptCall");
        return OCHA_READY;
    }
    int display(ocha_session env) {
        if (!vm)
            return 0;
        out.pixels.swap(vm->pixels);
        // Cursor feedback for the virtual mouse and keyboard on a touch screen.
        int cx = vm->focusX, cy = vm->focusY;
        if (cx < 0 && vm->mouseVisible) {
            cx = vm->mouseX;
            cy = vm->mouseY;
        }
        if (cx >= 0 && cy >= 0) {
            for (int j = -5; j <= 5; j++)
                for (int i = -5; i <= 5; i++) {
                    int x = cx + i, y = cy + j, d = i * i + j * j;
                    if (x >= 0 && x < Machine::width && y >= 0 && y < Machine::height && d >= 5 &&
                        d <= 24)
                        out.pixels[y * Machine::width + x] =
                            d >= 9 && d <= 17 ? 0xff00d8ff : 0xff20180a;
                }
        }
        out.present();
        for (const auto &t : vm->labels) {
            float x = 160.f + 1.5f * t.x;
            ocha_draw_text(env, t.center, x, 1.5f * t.y, 24.f, 1.5f * t.w, t.argb, t.text.c_str());
        }
        out.pixels.swap(vm->pixels);
        return ocha_request_frames(env, !paused && !vm->ended && !failed);
    }
    int onStart(ocha_session env, ocha_event) {
        if (!vm || !out.resize(Machine::width, Machine::height) ||
            !out.attach(env, ocha_window(env), false))
            return -1;
        paused = failed = false;
        input = {};
        elapsed = 0;
        recording = make_unique<Recording>();
        recording->fingerprint = project.fingerprint;
        static constexpr const char *keys[] = {
            "ArrowLeft", "ArrowUp", "ArrowRight", "ArrowDown", "Enter", "Escape", "KeyA",
            "KeyS",      "KeyQ",    "KeyW",       "ShiftLeft", "Space", "F5",     "F9"};
        static constexpr const char *names[] = {"左", "上", "右", "下",   "确定", "取消", "A",
                                                "S",  "Q",  "W",  "加速", "空格", "快存", "快读"};
        vector<OchaControl> controls;
        for (int i = 0; i < 14; ++i) {
            ocha_input(env, 30 + i, OCHA_DEV_KEY, keys[i], names[i]);
            controls.push_back(ocha_button(30 + i, names[i]));
        }
        ocha_ui(env, controls.data(), unsigned(controls.size()));
        return display(env);
    }
    bool restore(ocha_session env, const char *slot = "srpgstudio") {
        auto saved = make_unique<Recording>();
        if (!ocha::runtime::loadSaveFile(ocha_save_dir(env), slot, saved.get(),
                                         sizeof(Recording)) ||
            !saved->valid(project.fingerprint))
            return false;
        auto next = make_unique<Machine>();
        if (!next->start(project))
            return false;
        auto until = Budget::Clock::now() + chrono::milliseconds(2500);
        u32 left = saved->total;
        for (u32 i = 0; i < saved->count; ++i) {
            const auto &run = saved->runs[i];
            for (u32 t = 0; t < run.ticks; ++t)
                if (Budget::Clock::now() > until || !next->tick(run.input, --left != 0))
                    return false;
        }
        input = {};
        elapsed = 0;
        failed = false;
        vm = std::move(next);
        recording = std::move(saved);
        return true;
    }
    int onInput(ocha_session env, ocha_event e) {
        if (paused || !vm || !recording)
            return 0;
        int k = e->action - 30;
        if (k >= 0 && k < 12) {
            auto bit = 1u << k;
            if (e->phase == OCHA_PHASE_DOWN) {
                if (!(input.held & bit))
                    input.pressed |= bit;
                input.held |= bit;
            } else if (e->phase == OCHA_PHASE_UP || e->phase == OCHA_PHASE_CANCEL) {
                if (e->phase == OCHA_PHASE_UP && !(input.held & bit))
                    input.pressed |= bit;
                input.held &= ~bit;
            }
        } else if (e->phase == OCHA_PHASE_UP && k == 12) {
            bool ok = !failed && recording->valid(project.fingerprint) &&
                      ocha::runtime::writeSaveFile(ocha_save_dir(env), "srpgstudio",
                                                   recording.get(), sizeof(Recording));
            ocha_notify(env, OCHA_NOTICE_MESSAGE, ok ? "进度已保存" : "存档失败或回放长度超限");
        } else if (e->phase == OCHA_PHASE_UP && k == 13) {
            if (!restore(env))
                ocha_notify(env, OCHA_NOTICE_MESSAGE, "无法读取当前工程的存档");
            return display(env);
        }
        return 0;
    }
    int onTouch(ocha_session, ocha_event e) {
        if (paused || !(e->x >= 160 && e->x < 1120 && e->y >= 0 && e->y < 720))
            return 0;
        auto x = uint16_t((e->x - 160) / 1.5f), y = uint16_t(e->y / 1.5f);
        if (x != input.x || y != input.y)
            input.pressed |= 1u << 12;
        input.x = x;
        input.y = y;
        input.pressed |= 1u << 13;
        return 0;
    }
    int onFrame(ocha_session env, ocha_event e) {
        if (!vm || paused || !recording)
            return 0;
        if (isfinite(e->dt))
            elapsed += clamp(e->dt, 0.f, .1f) * 60.;
        while (!failed && !vm->ended && elapsed >= 1) {
            elapsed -= 1;
            if (!vm->tick(input)) {
                failed = true;
                string reason = "SRPG Studio 场景执行中止 " + vm->error;
                ocha_notify(env, OCHA_NOTICE_MESSAGE, reason.c_str());
                break;
            }
            recording->record(input);
            if (vm->interruption == 1) {
                if (!recording->valid(project.fingerprint) ||
                    !ocha::runtime::writeSaveFile(ocha_save_dir(env), "srpgstudio-interrupt",
                                                  recording.get(), sizeof(Recording)))
                    ocha_notify(env, OCHA_NOTICE_MESSAGE, "无法写入中断存档");
            } else if (vm->interruption == 2) {
                if (!restore(env, "srpgstudio-interrupt"))
                    ocha_notify(env, OCHA_NOTICE_MESSAGE, "无法读取中断存档");
                break;
            }
            input.pressed = 0;
        }
        return display(env);
    }
    int onSurface(ocha_session env, ocha_event e) {
        if (!out.attach(env, e->window, paused))
            return -1;
        return display(env);
    }
    int onPause(ocha_session env, ocha_event) {
        paused = true;
        input = {};
        return ocha_request_frames(env, false);
    }
    int onResume(ocha_session env, ocha_event) {
        paused = false;
        return display(env);
    }
    int onStop(ocha_session env, ocha_event) {
        out.detach();
        vm.reset();
        recording.reset();
        return ocha_request_frames(env, false);
    }
};
} // namespace srpgstudio
