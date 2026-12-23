#pragma once
#include "runtime/native_output.hpp"
#include "runtime/bitmap.hpp"
#include "../../../third_party/lua54/state.hpp"
#include <ctime>

namespace defold {
using namespace ocha::playback;
struct Runtime {
    struct Label {
        string text;
        float x, y, size, width;
        u32 color;
    };
    struct Key {
        string name, action, code;
        bool held = false, changed = false;
    };
    lua54::State vm;
    ocha::runtime::Output out;
    vector<Key> keys;
    map<string, Entry> files;
    const Entry *font = nullptr;
    map<string, int> atlas;
    vector<ocha::runtime::Bitmap> images;
    vector<Label> labels;
    Bytes pending;
    size_t remaining = 16u << 20, budget = 0;
    double elapsed = 0;
    float x = 0, y = 0;
    bool paused = false, failed = false;
    static Runtime &self(lua_State *L) { return lua54::State::instance<Runtime>(L); }
    static u32 channel(lua_State *L, int i) {
        double n = luaL_checknumber(L, i);
        return isfinite(n) ? u32(clamp(n, 0., 1.) * 255 + .5) : 0;
    }
    static int viewport(lua_State *L) {
        auto w = luaL_checkinteger(L, 1), h = luaL_checkinteger(L, 2);
        if (w < 1 || w > 4096 || h < 1 || h > 4096 || w * h > 8388608 ||
            !self(L).out.resize(unsigned(w), unsigned(h)))
            return luaL_error(L, "invalid display size");
        return 0;
    }
    static int background(lua_State *L) {
        auto &r = self(L);
        auto &px = r.out.pixels;
        fill(px.begin(), px.end(),
             0xff000000 | channel(L, 1) | (channel(L, 2) << 8) | (channel(L, 3) << 16));
        r.labels.clear();
        r.budget = 32u << 20;
        return 0;
    }
    static int caption(lua_State *L) {
        auto &r = self(L);
        size_t n;
        auto s = luaL_checklstring(L, 1, &n);
        if (n > 4096 || r.labels.size() >= 128)
            return luaL_error(L, "label limit");
        float v[4];
        for (int i = 0; i < 4; i++) {
            v[i] = float(luaL_checknumber(L, 2 + i));
            if (!isfinite(v[i]) || abs(v[i]) > 100000)
                return luaL_error(L, "invalid label transform");
        }
        u32 color = 0xff000000 | (channel(L, 6) << 16) | (channel(L, 7) << 8) | channel(L, 8);
        r.labels.push_back({string(s, n), v[0], v[1], v[2], v[3], color});
        return 0;
    }
    static const char *path(lua_State *L) {
        size_t n;
        const char *s = luaL_checklstring(L, 1, &n);
        if (n && *s == '/') {
            s++;
            n--;
        }
        if (!ocha_valid_path_n(s, n) || strlen(s) != n)
            luaL_error(L, "invalid project path");
        return s;
    }
    static int selectFont(lua_State *L) {
        auto &r = self(L);
        auto name = path(L);
        auto it = r.files.find(name);
        if (it == r.files.end() || (!it->first.ends_with(".ttf") && !it->first.ends_with(".otf")))
            return luaL_error(L, "missing font %s", name);
        if (r.font && r.font != &it->second)
            return luaL_error(L, "multiple label fonts");
        r.font = &it->second;
        return 0;
    }
    static int read(lua_State *L) {
        auto &r = self(L);
        const char *name = path(L);
        auto it = r.files.find(name);
        if (it == r.files.end() || it->first.ends_with(".png") ||
            (r.pending = it->second.read(4u << 20)).empty())
            return luaL_error(L, "missing Defold asset %s", name);
        lua_pushlstring(L, (const char *)r.pending.data(), r.pending.size());
        return 1;
    }
    int loadImage(const char *name) {
        auto it = files.find(name);
        if (it == files.end() || !it->first.ends_with(".png"))
            return -1;
        if (auto a = atlas.find(name); a != atlas.end())
            return a->second;
        if (images.size() >= 4096)
            return -1;
        ocha::runtime::Bitmap png;
        if (!png.decode(it->second.read(16u << 20), remaining))
            return -1;
        images.push_back(std::move(png));
        return atlas[name] = int(images.size() - 1);
    }
    static int texture(lua_State *L) {
        const char *name = path(L);
        int id = self(L).loadImage(name);
        if (id < 0)
            return luaL_error(L, "cannot decode %s", name);
        lua_pushinteger(L, id);
        return 1;
    }
    static int paint(lua_State *L) {
        auto &r = self(L);
        size_t id = size_t(luaL_checkinteger(L, 1));
        if (id >= r.images.size() ||
            !r.images[id].paint(r.out.pixels.data(), r.out.width, r.out.height,
                                luaL_checknumber(L, 2), r.out.height - luaL_checknumber(L, 3),
                                luaL_checknumber(L, 4), luaL_checknumber(L, 5),
                                -luaL_checknumber(L, 6), r.budget))
            return luaL_error(L, "invalid sprite transform or pixel limit");
        return 0;
    }
    static int binding(lua_State *L) {
        auto &r = self(L);
        const char *name = luaL_checkstring(L, 1), *action = luaL_checkstring(L, 2);
        if (strlen(name) > 64 || strlen(action) > 64 || r.keys.size() >= 64)
            return luaL_error(L, "input limit");
        static const map<string, string> codes = {
            {"KEY_UP", "ArrowUp"},       {"KEY_DOWN", "ArrowDown"},     {"KEY_LEFT", "ArrowLeft"},
            {"KEY_RIGHT", "ArrowRight"}, {"KEY_SPACE", "Space"},        {"KEY_ENTER", "Enter"},
            {"KEY_ESC", "Escape"},       {"KEY_BACKSPACE", "Backspace"}};
        string k = name, code;
        if (auto p = codes.find(k); p != codes.end())
            code = p->second;
        else if (k.size() == 5 && k.starts_with("KEY_"))
            code = (isdigit(static_cast<unsigned char>(k[4])) ? "Digit" : "Key") + k.substr(4);
        else if (k != "MOUSE_BUTTON_1" && k != "TOUCH_MULTI")
            return 0;
        r.keys.push_back({k, action, code});
        return 0;
    }
    int onParse(ocha_session env) {
        string entry = ocha_get(env, OCHA_FIELD_ENTRY);
        auto root = entry.substr(0, entry.rfind('/') + 1);
        if (entry != root + "game.project")
            return ocha_index_only(env, "需要 Defold 原工程及场景资源");
        for (auto pattern :
             {"game.project", ".collection", ".go", ".sprite", ".atlas", ".script", ".lua",
              ".input_binding", ".collisionobject", ".font", ".ttf", ".otf", ".label", ".png"}) {
            auto list = ocha_list_files(env, pattern);
            char file[1025];
            while (ocha_next_path(&list, file, sizeof(file)) > 0) {
                if (!string_view(file).starts_with(root) || !ocha_valid_path(file))
                    continue;
                if (files.size() >= 65536)
                    return ocha_index_only(env, "Defold 工程文件过多");
                string full = string(ocha_data_dir(env)) + "/" + file;
                auto n = fileSize(full);
                if (n && n <= 16u << 20)
                    files.emplace(file + root.size(), Entry{full, 0, u32(n)});
            }
        }
        static const luaL_Reg api[] = {{"read_asset", read},
                                       {"viewport", viewport},
                                       {"texture", texture},
                                       {"background", background},
                                       {"caption", caption},
                                       {"paint", paint},
                                       {"bind", binding},
                                       {"select_font", selectFont},
                                       {"now",
                                        [](lua_State *L) {
                                            lua_pushinteger(L, time(nullptr));
                                            return 1;
                                        }},
                                       {nullptr, nullptr}};
        static constexpr char scene[] =
#include "collection.inc"
            ;
        if (!vm.start(this, api, "@collection", scene, sizeof(scene) - 1))
            return ocha_index_only(env, ("Defold " + vm.error).c_str());
        ocha_set(env, OCHA_FIELD_RUNTIME, "Defold Collection / Lua");
        return OCHA_READY;
    }
    float scale() const { return min(1280.f / out.width, 720.f / out.height); }
    int display(ocha_session env) {
        out.present();
        float s = scale();
        for (auto &t : labels)
            ocha_draw_text(env, 1, 640 + (t.x - out.width * .5f) * s,
                           360 + (out.height * .5f - t.y - t.size * .5f) * s, t.size * s,
                           t.width * s, t.color, t.text.c_str());
        return ocha_request_frames(env, !paused && !failed);
    }
    int onStart(ocha_session env, ocha_event) {
        if (!out.attach(env, ocha_window(env), false))
            return -1;
        if (font)
            ocha_set_font(env, font->path.c_str(), font->offset, font->size);
        vector<OchaControl> controls;
        for (unsigned i = 0; i < keys.size(); i++) {
            auto &key = keys[i];
            if (key.code.empty())
                continue;
            ocha_input(env, 30 + i, OCHA_DEV_KEY, key.code.c_str(), key.action.c_str());
            controls.push_back(ocha_button(30 + i, key.action.c_str()));
        }
        if (!controls.empty())
            ocha_ui(env, controls.data(), unsigned(controls.size()));
        return display(env);
    }
    void fail(ocha_session env) {
        failed = true;
        ocha_notify(env, OCHA_NOTICE_MESSAGE, ("Defold 执行中止 " + vm.error).c_str());
        ocha_request_frames(env, false);
    }
    bool send(Key &key, bool down, bool changed) {
        auto L = vm.L;
        lua_getglobal(L, "input_event");
        lua_pushstring(L, key.name.c_str());
        lua_pushboolean(L, down);
        lua_pushboolean(L, changed);
        lua_pushnumber(L, x);
        lua_pushnumber(L, y);
        return vm.call(5);
    }
    void action(ocha_session env, Key &key, int phase) {
        if (paused || failed)
            return;
        bool down = phase == OCHA_PHASE_DOWN;
        if (!down && phase != OCHA_PHASE_UP && phase != OCHA_PHASE_CANCEL)
            return;
        if (!key.held && phase == OCHA_PHASE_UP && !send(key, true, true)) {
            fail(env);
            return;
        }
        if ((key.held != down || phase == OCHA_PHASE_UP) && !send(key, down, true))
            fail(env);
        key.held = down;
        key.changed = true;
    }
    int onInput(ocha_session env, ocha_event e) {
        unsigned index = e->action - 30;
        if (index < keys.size())
            action(env, keys[index], e->phase);
        return 0;
    }
    int onDown(ocha_session env, ocha_event e) { return onTouch(env, e); }
    int onCancel(ocha_session env, ocha_event e) { return onTouch(env, e); }
    int onTouch(ocha_session env, ocha_event e) {
        x = (e->x - 640) / scale() + out.width * .5f;
        y = (360 - e->y) / scale() + out.height * .5f;
        for (auto &key : keys)
            if (key.code.empty())
                action(env, key, e->phase);
        return 0;
    }
    int onFrame(ocha_session env, ocha_event e) {
        if (paused || failed)
            return 0;
        if (isfinite(e->dt))
            elapsed += clamp(e->dt, 0.f, .1f) * 60.;
        auto L = vm.L;
        while (elapsed >= 1) {
            elapsed -= 1;
            for (auto &key : keys) {
                if (key.held && !key.changed && !send(key, true, false)) {
                    fail(env);
                    return 0;
                }
                key.changed = false;
            }
            lua_getglobal(L, "update_scene");
            lua_pushnumber(L, 1. / 60);
            if (!vm.call(1)) {
                fail(env);
                return 0;
            }
        }
        lua_getglobal(L, "render_scene");
        if (!vm.call(0)) {
            fail(env);
            return 0;
        }
        return display(env);
    }
    int onSurface(ocha_session env, ocha_event e) {
        if (!out.attach(env, e->window, paused))
            return -1;
        return display(env);
    }
    int onPause(ocha_session env, ocha_event) {
        for (auto &key : keys)
            if (key.held)
                action(env, key, OCHA_PHASE_CANCEL);
        paused = true;
        return ocha_request_frames(env, false);
    }
    int onResume(ocha_session env, ocha_event) {
        paused = false;
        return display(env);
    }
    int onStop(ocha_session env, ocha_event) {
        out.detach();
        return ocha_request_frames(env, false);
    }
};
} // namespace defold
