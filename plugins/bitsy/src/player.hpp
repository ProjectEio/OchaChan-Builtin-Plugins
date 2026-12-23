#pragma once
#include "world.hpp"
#include "formats.hpp"
#include "runtime/inputs.hpp"
#include "runtime/gpu_renderer.hpp"
#include <cmath>

namespace ocha::bitsy {
struct Player {
    World game;
    runtime::GpuRenderer gpu;
    array<u32, 128 * 128> rgba{};
    u32 texture = 0;
    bool dirty = true;

    void detach() {
        if (gpu.makeCurrent() && texture) gpu.deleteTexture(texture);
        texture = 0;
        gpu.destroy();
        dirty = true;
    }
    int onParse(ocha_session env) {
        detach();
        game = {};
        string entry = ocha_get(env, OCHA_FIELD_ENTRY);
        string path = string(ocha_data_dir(env)) + "/" + entry;
        auto *file = runtime::openBinary(path.c_str(), "rb");
        if (!file) return OCHA_INDEX_ONLY;
        auto n = runtime::seekOffset(file, 0, SEEK_END) ? runtime::tellOffset(file) : 0;
        string data;
        if (n && n <= (8u << 20) && runtime::seekOffset(file, 0, SEEK_SET)) {
            data.resize(n);
            if (fread(data.data(), 1, n, file) != n) data.clear();
        }
        fclose(file);
        if (data.starts_with("\xef\xbb\xbf")) data.erase(0, 3);
        if (auto pos = data.find("id=\"exportedGameData\""); pos != data.npos) {
            pos = data.find('>', pos);
            auto end = data.find("</script>", pos);
            if (end == data.npos) return OCHA_INDEX_ONLY;
            data = data.substr(pos + 1, end - pos - 1);
        }
        if (!game.parse(data)) {
            return ocha_index_only(env, "Bitsy 数据缺少有效地图、调色板、角色或起始位置");
        }
        ocha_set(env, OCHA_FIELD_RUNTIME, "Bitsy");
        ocha_set(env, OCHA_FIELD_FORMAT, "Bitsy Game Data");
        ocha_set(env, OCHA_FIELD_TITLE, game.title.c_str());
        return OCHA_READY;
    }

    void draw(ocha_session env) {
        bool ready = gpu.beginFrame();
        if (ready) {
            if (dirty) {
                game.pixels(rgba);
                if (texture) gpu.deleteTexture(texture);
                texture = gpu.uploadTexture(rgba.data(), 128, 128);
#ifdef __ANDROID__
                glBindTexture(GL_TEXTURE_2D, texture);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                glBindTexture(GL_TEXTURE_2D, 0);
#endif
                dirty = false;
            }
            gpu.drawQuad(texture, 320, 40, 640, 640, 0xffffffff, false);
            if (!game.message.empty()) gpu.drawColorRect(272, 514, 736, 166, 0xf0000000);
            gpu.endFrame();
        }
        if (!game.message.empty())
            ocha_draw_text(env, 1, 300, 538, 24, 680, 0xffffffff, game.message.c_str());
        if (game.animated) ocha_notify(env, OCHA_NOTICE_TIMER, "400");
    }
    ~Player() { detach(); }

    int onStart(ocha_session env, ocha_event e) {
        runtime::navigationInputs(env);
        ocha_input(env, OCHA_ACT_UP, OCHA_DEV_KEY, "KeyW", "上");
        ocha_input(env, OCHA_ACT_DOWN, OCHA_DEV_KEY, "KeyS", "下");
        ocha_input(env, OCHA_ACT_LEFT, OCHA_DEV_KEY, "KeyA", "左");
        ocha_input(env, OCHA_ACT_RIGHT, OCHA_DEV_KEY, "KeyD", "右");
        return onSurface(env, e);
    }
    int onSurface(ocha_session env, ocha_event e) {
        detach();
        return e->window && !gpu.attachWindow(e->window, ocha_view_width(env), ocha_view_height(env))
                   ? -1 : 0;
    }
    int onFrame(ocha_session env, ocha_event) {
        if (dirty) {
            if (game.message.empty())
                ocha_ui(env, {ocha_button(OCHA_ACT_UP, "上"), ocha_button(OCHA_ACT_LEFT, "左"),
                              ocha_button(OCHA_ACT_RIGHT, "右"), ocha_button(OCHA_ACT_DOWN, "下"),
                              ocha_button(OCHA_ACT_QSAVE, "快存"), ocha_button(OCHA_ACT_QLOAD, "快读")});
            else
                ocha_ui(env, {ocha_button(OCHA_ACT_CONFIRM, "继续对话")});
        }
        draw(env);
        return 0;
    }
    int onTimer(ocha_session, ocha_event) {
        ++game.tick;
        dirty = true;
        return 0;
    }
    int onTouch(ocha_session, ocha_event e) {
        float x = e->x - 640, y = e->y - 360;
        if (fabsf(x) > fabsf(y)) game.step(x > 0 ? 1 : -1, 0);
        else game.step(0, y > 0 ? 1 : -1);
        dirty = true;
        return 0;
    }
    int onInput(ocha_session env, ocha_event event) {
        if (event->phase != OCHA_PHASE_UP) return 0;
        switch (event->action) {
        case OCHA_ACT_CONFIRM: game.step(0, 0); break;
        case OCHA_ACT_UP: game.step(0, -1); break;
        case OCHA_ACT_DOWN: game.step(0, 1); break;
        case OCHA_ACT_LEFT: game.step(-1, 0); break;
        case OCHA_ACT_RIGHT: game.step(1, 0); break;
        case OCHA_ACT_SAVE:
        case OCHA_ACT_QSAVE:
            ocha_notify(env, OCHA_NOTICE_MESSAGE, runtime::writeSaveFile(ocha_save_dir(env), "bitsy",
                        &game.state, sizeof(State)) ? "已保存进度" : "无法保存进度");
            break;
        case OCHA_ACT_LOAD:
        case OCHA_ACT_QLOAD: {
            State saved;
            if (runtime::loadSaveFile(ocha_save_dir(env), "bitsy", &saved, sizeof(State)) &&
                saved.signature == game.start.signature && saved.room < game.rooms.size() &&
                saved.cell < 256) {
                game.state = saved;
                game.message.clear();
                game.ending = false;
                ocha_notify(env, OCHA_NOTICE_MESSAGE, "已恢复进度");
            } else ocha_notify(env, OCHA_NOTICE_MESSAGE, "没有可用存档");
            break;
        }
        }
        dirty = true;
        return 0;
    }
};
} // namespace ocha::bitsy
