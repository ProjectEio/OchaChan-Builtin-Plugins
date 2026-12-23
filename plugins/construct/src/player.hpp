#pragma once
#include "events.hpp"
#include "runtime/image.hpp"
#include "runtime/inputs.hpp"

namespace construct {
struct Runtime {
    Resources arc;
    Game game;
    Screen screen;
    bool paused = false;
    ~Runtime() { screen.clear(); }
    int onParse(ocha_session env) {
        string entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        if (!lower(entry).ends_with(".c3proj"))
            return ocha_index_only(env, "此入口是导出的脚本，原生执行需要 Construct 3 工程目录");
        auto root = entry.substr(0, entry.rfind('/') + 1);
        for (auto ext : {".c3proj", ".json", ".png", ".webp", ".jpg", ".bmp"}) {
            auto list = ocha_list_files(env, ext);
            char path[1025];
            while (ocha_next_path(&list, path, sizeof(path)) > 0) {
                if (!ocha_valid_path(path) || !string_view(path).starts_with(root))
                    continue;
                auto rel = resourceName(path + root.size());
                auto full = string(ocha_data_dir(env)) + "/" + path;
                auto size = fileSize(full);
                if (size && size <= 32u << 20)
                    arc.files[rel] = Entry{full, 0, u32(size)};
            }
        }
        if (!game.open(arc, entry.substr(root.size())))
            return ocha_index_only(env, ("Construct 3 无法执行 " + game.error).c_str());
        ocha_set(env, OCHA_FIELD_RUNTIME, "Construct 3");
        return OCHA_READY;
    }
    int draw(ocha_session env) {
        if (!game.valid)
            return -1;
        double scale = min(1280. / game.width, 720. / game.height);
        double left = (1280 - game.width * scale) / 2, top = (720 - game.height * scale) / 2;
        if (screen.ready && !screen.beginFrame())
            return -1;
        screen.drawColorRect(left, top, game.width * scale, game.height * scale, game.background);
        vector<const Object *> sprites;
        for (auto &o : game.objects)
            if (!o.dead && o.visible)
                sprites.push_back(&o);
        sort(sprites.begin(), sprites.end(),
             [](auto a, auto b) { return tie(a->layer, a->z) < tie(b->layer, b->z); });
        for (auto o : sprites) {
            if (o->flash > game.time && o->on + o->off > 0 &&
                fmod(o->flash - game.time, o->on + o->off) < o->off)
                continue;
            auto x = left + (o->x - o->width * o->ox) * scale,
                 y = top + (o->y - o->height * o->oy) * scale;
            if (o->image.empty())
                ocha_draw_text(env, 0, x, y, scale * o->font, scale * o->width, o->color,
                               o->text.c_str());
            else if (screen.ready) {
                auto tex = screen.texture(arc, o->image);
                if (!tex.id) {
                    ocha_set(env, OCHA_FIELD_REASON, ("图像解码失败 " + o->image).c_str());
                    return -1;
                }
                screen.drawQuad(tex.id, x, y, o->width * scale, o->height * scale, o->color, false,
                                o->angle * .017453293);
            }
        }
        if (screen.ready)
            screen.endFrame();
        return 0;
    }
    int onSurface(ocha_session env, ocha_event e) {
        screen.clear();
        if (!e->window)
            return 0;
        if (!screen.attachWindow(e->window, u32(e->width), u32(e->height)))
            return -1;
        return draw(env);
    }
    int onStart(ocha_session env, ocha_event) {
        for (auto [key, name] : {pair{37, "ArrowLeft"},
                                 {38, "ArrowUp"},
                                 {39, "ArrowRight"},
                                 {40, "ArrowDown"},
                                 {13, "Enter"},
                                 {32, "Space"}})
            ocha_input(env, key, OCHA_DEV_KEY, name, name);
        if (ocha_window(env) &&
            !screen.attachWindow(ocha_window(env), ocha_view_width(env), ocha_view_height(env)))
            return -1;
        ocha_request_frames(env, true);
        return draw(env);
    }
    int onFrame(ocha_session env, ocha_event e) {
        if (paused)
            return 0;
        if (!game.step(clamp(double(e->dt), 0., .25)))
            return stopWithError(env);
        ocha_request_frames(env, true);
        return draw(env);
    }
    int stopWithError(ocha_session env) {
        ocha_set(env, OCHA_FIELD_REASON,
                 game.error.empty() ? "事件表达式无效" : game.error.c_str());
        return -1;
    }
    int onInput(ocha_session env, ocha_event e) {
        return paused || e->phase != OCHA_PHASE_DOWN || game.step(0, e->action)
                   ? 0
                   : stopWithError(env);
    }
    int onTouch(ocha_session env, ocha_event e) {
        if (paused)
            return 0;
        auto x = e->x - 640, y = e->y - 360;
        int key = abs(x) > abs(y) ? (x < 0 ? 37 : 39) : (y < 0 ? 38 : 40);
        return game.step(0, key) ? 0 : stopWithError(env);
    }
    int onPause(ocha_session env, ocha_event) {
        paused = true;
        return ocha_request_frames(env, false);
    }
    int onResume(ocha_session env, ocha_event) {
        paused = false;
        return ocha_request_frames(env, true);
    }
    int onStop(ocha_session env, ocha_event) {
        screen.clear();
        return ocha_request_frames(env, false);
    }
};
} // namespace construct
