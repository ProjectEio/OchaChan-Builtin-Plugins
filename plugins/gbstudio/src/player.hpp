#pragma once
#include "core.h"
#include "formats.hpp"
#include "runtime/inputs.hpp"
#include "runtime/gpu_renderer.hpp"
#include "runtime/io.hpp"
#include <algorithm>
#include <vector>
#ifdef __ANDROID__
#include <aaudio/AAudio.h>
#endif

namespace ocha::gb {
inline bool header(const unsigned char *data, unsigned long long size) {
    if (data[0x148] > 8 || data[0x149] > 5 || size != (32768u << data[0x148])) return false;
    unsigned char sum = 0;
    for (int i = 0x134; i <= 0x14c; ++i) sum -= data[i] + 1;
    return sum == data[0x14d];
}

struct Player {
    GbMachine *machine = nullptr;
    std::vector<uint8_t> rom;
    runtime::GpuRenderer gpu;
    unsigned texture = 0, held = 0, pulse = 0;
    bool started = false, paused = false;
    double elapsed = 0;
    char saveName[32]{};
#ifdef __ANDROID__
    AAudioStream *sound = nullptr;
    void audioStart() {
        if (sound) return;
        AAudioStreamBuilder *builder = nullptr;
        if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK) return;
        AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
        AAudioStreamBuilder_setChannelCount(builder, 2);
        AAudioStreamBuilder_setSampleRate(builder, GB_RATE);
        auto result = AAudioStreamBuilder_openStream(builder, &sound);
        AAudioStreamBuilder_delete(builder);
        if (result != AAUDIO_OK) sound = nullptr;
        if (sound && AAudioStream_requestStart(sound) != AAUDIO_OK) audioStop();
    }
    void audioStop() {
        if (!sound) return;
        AAudioStream_requestStop(sound);
        AAudioStream_close(sound);
        sound = nullptr;
    }
#else
    void audioStart() {}
    void audioStop() {}
#endif

    void detach() {
        audioStop();
        if (texture && gpu.makeCurrent()) gpu.deleteTexture(texture);
        texture = 0;
        gpu.destroy();
    }
    void persist(ocha_session env) {
        if (!machine || !started) return;
        unsigned size;
        auto *ram = gb_sram(machine, &size);
        if (size && !runtime::writeSaveFile(ocha_save_dir(env), saveName, ram, size))
            ocha_notify(env, OCHA_NOTICE_MESSAGE, "卡带存档写入失败");
    }
    void stop() {
        detach();
        gb_destroy(machine);
        machine = nullptr;
        std::vector<uint8_t>().swap(rom);
        started = paused = false;
        elapsed = 0;
        held = pulse = 0;
    }
    ~Player() { stop(); }

    int onParse(ocha_session env) {
        stop();
        if (!ocha_equal(ocha_get(env, OCHA_FIELD_FORMAT), "Game Boy"))
            return ocha_index_only(env, "请用 GB Studio 导出 .gb 文件或本地网页");
        char path[2048];
        if (!runtime::joinPath(path, sizeof(path), ocha_data_dir(env), ocha_get(env, OCHA_FIELD_ENTRY)))
            return OCHA_INDEX_ONLY;
        auto *file = runtime::openBinary(path, "rb");
        if (!file) return OCHA_INDEX_ONLY;
        auto n = runtime::seekOffset(file, 0, SEEK_END) ? runtime::tellOffset(file) : 0;
        if (n >= 32768 && n <= (8u << 20) && runtime::seekOffset(file, 0, SEEK_SET)) {
            rom.resize(n);
            if (fread(rom.data(), 1, n, file) != n) rom.clear();
        }
        fclose(file);
        if (rom.empty() || !header(rom.data(), rom.size()))
            return OCHA_DECLINED;
        if (rom[0x143] == 0xc0) return ocha_index_only(env, "此游戏需要 Game Boy Color");
        machine = gb_create(rom.data(), rom.size());
        if (!machine) return ocha_index_only(env, "此卡带的存储控制器暂不支持");
        snprintf(saveName, sizeof(saveName), "gb-%08x",
                 runtime::fnv1a(rom.data(), unsigned(rom.size())));
        unsigned size;
        auto *ram = gb_sram(machine, &size);
        if (size && !runtime::loadSaveFile(ocha_save_dir(env), saveName, ram, size))
            memset(ram, 0xff, size);
        if (!gb_step(machine, 0)) {
            stop();
            return ocha_index_only(env, "卡带初始化时停止，未能完成首帧");
        }
        ocha_set(env, OCHA_FIELD_RUNTIME, "Game Boy");
        return OCHA_READY;
    }
    enum { Start = OCHA_ACT_USER, Select };
    static unsigned button(ocha_event e) {
        switch (e->action) {
        case Start: return 8;
        case Select: return 4;
        case OCHA_ACT_CONFIRM: return 1;
        case OCHA_ACT_BACK: return 2;
        case OCHA_ACT_RIGHT: return 16;
        case OCHA_ACT_LEFT: return 32;
        case OCHA_ACT_UP: return 64;
        case OCHA_ACT_DOWN: return 128;
        default: return 0;
        }
    }
    int frame(ocha_session env, float dt) {
        constexpr double seconds = 70224.0 / 4194304.0;
        if (!paused) elapsed += std::clamp(double(dt), 0.0, 0.1);
        while (elapsed >= seconds && !paused) {
            elapsed -= seconds;
            if (!gb_step(machine, held | pulse)) {
                paused = true;
                audioStop();
                ocha_notify(env, OCHA_NOTICE_MESSAGE, "卡带执行中断");
                break;
            }
            pulse = 0;
#ifdef __ANDROID__
            if (sound) {
                unsigned frames;
                const int16_t *samples = gb_audio(machine, &frames);
                AAudioStream_write(sound, samples, int32_t(frames), 0);
            }
#endif
        }
        if (gpu.beginFrame()) {
            const auto *pixels = gb_video(machine);
            if (!texture) {
                texture = gpu.uploadTexture(pixels, GB_WIDTH, GB_HEIGHT);
#ifdef __ANDROID__
                glBindTexture(GL_TEXTURE_2D, texture);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            } else {
                glBindTexture(GL_TEXTURE_2D, texture);
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, GB_WIDTH, GB_HEIGHT,
                                GL_RGBA, GL_UNSIGNED_BYTE, pixels);
#endif
            }
            gpu.drawQuad(texture, 240, 0, 800, 720, 0xffffffff, false);
            gpu.endFrame();
        }
        return ocha_request_frames(env, !paused);
    }

    int onStart(ocha_session env, ocha_event e) {
        runtime::navigationInputs(env);
        started = true;
        ocha_input(env, Start, OCHA_DEV_KEY, "Enter", "Start");
        ocha_input(env, Start, OCHA_DEV_GAMEPAD, "GamepadStart", "Start");
        ocha_input(env, Select, OCHA_DEV_KEY, "ShiftLeft", "Select");
        ocha_input(env, Select, OCHA_DEV_GAMEPAD, "GamepadSelect", "Select");
        ocha_input(env, OCHA_ACT_CONFIRM, OCHA_DEV_KEY, "KeyZ", "A");
        ocha_input(env, OCHA_ACT_BACK, OCHA_DEV_KEY, "KeyX", "B");
        ocha_ui(env, {ocha_button(OCHA_ACT_CONFIRM, "A"), ocha_button(OCHA_ACT_BACK, "B"),
                      ocha_button(Start, "Start"), ocha_button(Select, "Select"),
                      ocha_button(OCHA_ACT_LEFT, "左"), ocha_button(OCHA_ACT_RIGHT, "右"),
                      ocha_button(OCHA_ACT_UP, "上"), ocha_button(OCHA_ACT_DOWN, "下"),
                      ocha_button(OCHA_ACT_QSAVE, "快存"), ocha_button(OCHA_ACT_QLOAD, "快读")});
        return onSurface(env, e);
    }
    int onStop(ocha_session env, ocha_event) {
        persist(env);
        stop();
        return 0;
    }
    int onSurface(ocha_session env, ocha_event e) {
        detach();
        if (e->window && !gpu.attachWindow(e->window, ocha_view_width(env), ocha_view_height(env)))
            return -1;
        if (e->window && !paused) audioStart();
        return 0;
    }
    int onPause(ocha_session env, ocha_event) {
        paused = true;
        held = pulse = 0;
        audioStop();
        persist(env);
        return 0;
    }
    int onResume(ocha_session env, ocha_event) {
        paused = false;
        if (ocha_window(env)) audioStart();
        return 0;
    }
    int onInput(ocha_session env, ocha_event e) {
        unsigned mask = button(e);
        if (e->phase == OCHA_PHASE_DOWN) {
            held |= mask;
            pulse |= mask;
        } else {
            if (e->phase == OCHA_PHASE_UP && !(held & mask)) pulse |= mask;
            held &= ~mask;
            if (e->phase == OCHA_PHASE_CANCEL) pulse &= ~mask;
        }
        if (e->phase != OCHA_PHASE_UP) return 0;
        if (e->action == OCHA_ACT_QSAVE || e->action == OCHA_ACT_SAVE) {
            persist(env);
            ocha_notify(env, OCHA_NOTICE_MESSAGE, gb_snapshot(machine, 0) ? "已快存到本次会话" : "快存失败");
        }
        if (e->action == OCHA_ACT_QLOAD || e->action == OCHA_ACT_LOAD) {
            held = pulse = 0;
            ocha_notify(env, OCHA_NOTICE_MESSAGE, gb_snapshot(machine, 1) ? "已恢复进度" : "本次会话还没有快存");
        }
        return 0;
    }
    int onTouch(ocha_session, ocha_event e) {
        if (e->x >= 640) pulse |= e->y < 160 ? 8 : e->y > 600 ? 4 : e->x < 960 ? 2 : 1;
        else if (fabsf(e->x - 320) > fabsf(e->y - 360)) pulse |= e->x < 320 ? 32 : 16;
        else pulse |= e->y < 360 ? 64 : 128;
        return 0;
    }
    int onFrame(ocha_session env, ocha_event e) {
        return frame(env, e->dt);
    }
};
} // namespace ocha::gb
