#pragma once
#include "runtime/native_output.hpp"
#define STBI_ONLY_JPEG
#include "runtime/bitmap.hpp"
#include "json_mini.hpp"
#include "../../../third_party/lua54/state.hpp"
#include <ctime>

namespace cocos2d {
using namespace ocha::playback;
struct Runtime {
    struct Label {
        string text;
        float x, y, size, width;
    };
    struct Setting {
        char key[64];
        int value;
    };
    array<Setting, 128> settings{};
    string saveDir;
    lua54::State vm;
    ocha::runtime::Output out;
    vector<Label> labels;
    map<string, Entry> files;
    vector<ocha::runtime::Bitmap> images;
    map<string, int> cache;
    size_t remaining = 24u << 20, budget = 0;
    Bytes pending;
    bool dirty = false, adsRequested = false, paused = false, ended = false, failed = false,
         drawing = false, touched = false;
    double elapsed = 0;
    float tx = 0, ty = 0;
    static Runtime &self(lua_State *L) { return lua54::State::instance<Runtime>(L); }
    static int setting(lua_State *L, bool write) {
        auto &r = self(L);
        size_t len;
        auto name = luaL_checklstring(L, 1, &len);
        if (len == 0 || len >= 64 || strlen(name) != len)
            return luaL_error(L, "invalid preference key");
        int value = int(luaL_checkinteger(L, 2));
        for (auto &p : r.settings) {
            if (!p.key[0] || !strncmp(p.key, name, sizeof(p.key))) {
                if (!write) {
                    lua_pushinteger(L, p.key[0] ? p.value : value);
                    return 1;
                }
                memcpy(p.key, name, len + 1);
                p.value = value;
                r.dirty = true;
                return 0;
            }
        }
        return luaL_error(L, "preference limit");
    }
    static int viewport(lua_State *L) {
        auto w = luaL_checkinteger(L, 1), h = luaL_checkinteger(L, 2);
        if (w < 1 || h < 1 || w > 4096 || h > 4096 || w * h > 8388608 || !self(L).out.resize(w, h))
            return luaL_error(L, "invalid design resolution");
        return 0;
    }
    static int background(lua_State *L) {
        auto &r = self(L);
        r.budget = 32u << 20;
        r.ended = lua_toboolean(L, 1);
        r.labels.clear();
        fill(r.out.pixels.begin(), r.out.pixels.end(), 0xff000000);
        return 0;
    }
    static const char *path(lua_State *L) {
        size_t n;
        const char *s = luaL_checklstring(L, 1, &n);
        if (n != strlen(s) || !ocha_valid_path_n(s, n))
            luaL_error(L, "invalid resource name");
        return s;
    }
    static int exists(lua_State *L) {
        lua_pushboolean(L, self(L).files.contains(path(L)));
        return 1;
    }
    static int source(lua_State *L) {
        auto &r = self(L);
        auto name = path(L);
        auto p = r.files.find(name);
        if (p == r.files.end() || !p->first.ends_with(".lua") ||
            (r.pending = p->second.read(2u << 20)).empty())
            return luaL_error(L, "missing Lua source %s", name);
        auto &b = r.pending;
        auto offset = b.size() >= 3 && !memcmp(b.data(), "\xef\xbb\xbf", 3) ? 3 : 0;
        lua_pushlstring(L, (char *)b.data() + offset, b.size() - offset);
        return 1;
    }
    int loadImage(const char *name) {
        if (auto p = cache.find(name); p != cache.end())
            return p->second;
        auto p = files.find(name);
        if (p == files.end() || images.size() >= 4096)
            return -1;
        ocha::runtime::Bitmap img;
        if (!img.decode(p->second.read(16u << 20), remaining))
            return -1;
        images.push_back(std::move(img));
        return cache[name] = int(images.size() - 1);
    }
    static int texture(lua_State *L) {
        auto &r = self(L);
        auto name = path(L);
        auto i = r.loadImage(name);
        if (i < 0)
            return luaL_error(L, "invalid texture %s", name);
        lua_pushinteger(L, i);
        lua_pushinteger(L, r.images[i].w);
        lua_pushinteger(L, r.images[i].h);
        return 3;
    }
    static int paint(lua_State *L) {
        auto &r = self(L);
        size_t id = size_t(luaL_checkinteger(L, 1));
        if (id >= r.images.size() ||
            !r.images[id].paint(r.out.pixels.data(), r.out.width, r.out.height,
                                luaL_checknumber(L, 2), r.out.height - luaL_checknumber(L, 3),
                                luaL_checknumber(L, 4), luaL_checknumber(L, 5),
                                luaL_checknumber(L, 6), r.budget))
            return luaL_error(L, "sprite drawing limit");
        r.drawing = true;
        return 0;
    }
    static int rect(lua_State *L) {
        auto &r = self(L);
        static const ocha::runtime::Bitmap white{1, 1, {0xffffffff}};
        if (!white.paint(r.out.pixels.data(), r.out.width, r.out.height, luaL_checknumber(L, 2),
                         r.out.height - luaL_checknumber(L, 3), luaL_checknumber(L, 4),
                         luaL_checknumber(L, 5), 0, r.budget, u32(luaL_checkinteger(L, 1))))
            return luaL_error(L, "layer drawing limit");
        return 0;
    }
    static int caption(lua_State *L) {
        auto &r = self(L);
        size_t n;
        auto text = luaL_checklstring(L, 1, &n);
        float v[4];
        for (int i = 0; i < 4; i++) {
            v[i] = float(luaL_checknumber(L, i + 2));
            if (!isfinite(v[i]) || abs(v[i]) > 100000)
                return luaL_error(L, "label transform limit");
        }
        if (n > 4096 || r.labels.size() > 128)
            return luaL_error(L, "label limit");
        r.labels.push_back({string(text, n), v[0], v[1], v[2], v[3]});
        return 0;
    }
    static int gc(lua_State *L) {
        auto mode = luaL_checkstring(L, 1);
        if (!strcmp(mode, "collect"))
            lua_gc(L, LUA_GCCOLLECT);
        if (!strcmp(mode, "setpause"))
            lua_gc(L, LUA_GCSETPAUSE, int(luaL_checkinteger(L, 2)));
        if (!strcmp(mode, "setstepmul"))
            lua_gc(L, LUA_GCSETSTEPMUL, int(luaL_checkinteger(L, 2)));
        return 0;
    }
    int onParse(ocha_session env) {
        string entry = ocha_get(env, OCHA_FIELD_ENTRY);
        auto prefix = entry.substr(0, entry.rfind('/') + 1);
        if (entry != prefix + ".cocos-project.json")
            return ocha_index_only(env, "需要 Cocos2d-x Lua 工程");
        for (auto ext : {".cocos-project.json", ".lua", ".png", ".jpg", ".jpeg"}) {
            char name[1025];
            auto list = ocha_list_files(env, ext);
            while (ocha_next_path(&list, name, sizeof(name)) > 0) {
                if (!string_view(name).starts_with(prefix) || !ocha_valid_path(name))
                    continue;
                if (files.size() >= 65536)
                    return ocha_index_only(env, "Cocos2d-x 文件过多");
                string full = string(ocha_data_dir(env)) + "/" + name;
                auto len = fileSize(full);
                if (len && len <= 16u << 20)
                    files.emplace(name + prefix.size(), Entry{full, 0, u32(len)});
            }
        }
        auto raw = files[".cocos-project.json"].read(1u << 20);
        json_mini::Value doc;
        if (raw.empty() || !json_mini::parse(string_view((char *)raw.data(), raw.size()), doc) ||
            !doc.get("project_type") || doc.get("project_type")->s != "lua")
            return ocha_index_only(env, "Cocos2d-x 工程没有 Lua 项目声明");
        if (auto dir = ocha_save_dir(env))
            saveDir = dir;
        if (!ocha::runtime::loadSaveFile(saveDir.c_str(), "cocos2d", settings.data(),
                                         sizeof(settings)))
            settings = {};
        static const luaL_Reg api[] = {
            {"exists", exists},
            {"source", source},
            {"viewport", viewport},
            {"texture", texture},
            {"background", background},
            {"caption", caption},
            {"paint", paint},
            {"fill_rect", rect},
            {"gc", gc},
            {"get_integer", [](lua_State *L) { return setting(L, false); }},
            {"set_integer", [](lua_State *L) { return setting(L, true); }},
            {"now",
             [](lua_State *L) {
                 lua_pushinteger(L, time(nullptr));
                 return 1;
             }},
            {"ads",
             [](lua_State *L) {
                 self(L).adsRequested = true;
                 lua_pushboolean(L, 0);
                 return 1;
             }},
            {nullptr, nullptr}};
        static constexpr char scene[] =
#ifdef __ANDROID__
            "local platform=3\n"
#else
            "local platform=0\n"
#endif
#include "scene.inc"
            ;
        if (!vm.start(this, api, "@Cocos2d", scene, sizeof(scene) - 1) ||
            (!drawing && labels.empty()))
            return ocha_index_only(env, ("Cocos2d-x " + vm.error).c_str());
        ocha_set(env, OCHA_FIELD_RUNTIME, "Cocos2d-x Lua");
        return OCHA_READY;
    }
    float scale() const { return min(1280.f / out.width, 720.f / out.height); }
    int display(ocha_session env) {
        if (dirty) {
            if (!ocha::runtime::writeSaveFile(saveDir.c_str(), "cocos2d", settings.data(),
                                              sizeof(settings)))
                ocha_notify(env, OCHA_NOTICE_MESSAGE, "Cocos2d-x 无法保存设置");
            dirty = false;
        }
        if (adsRequested) {
            ocha_notify(env, OCHA_NOTICE_MESSAGE, "设备未接入广告服务");
            adsRequested = false;
        }
        out.present();
        float s = scale();
        for (auto &t : labels)
            ocha_draw_text(env, 1, 640 + (t.x - out.width * .5f) * s,
                           360 + (out.height * .5f - t.y - t.size * .5f) * s, t.size * s,
                           t.width * s, 0xffffffff, t.text.c_str());
        return ocha_request_frames(env, !paused && !ended && !failed);
    }
    int onStart(ocha_session env, ocha_event) {
        if (!out.attach(env, ocha_window(env), false))
            return -1;
        return display(env);
    }
    bool invoke(ocha_session env, int n) {
        if (vm.call(n))
            return true;
        failed = true;
        ocha_notify(env, OCHA_NOTICE_MESSAGE, ("Cocos2d-x 执行中止 " + vm.error).c_str());
        ocha_request_frames(env, false);
        return false;
    }
    int touch(ocha_session env, ocha_event e, int kind) {
        if (paused || failed || ended)
            return 0;
        tx = (e->x - 640) / scale() + out.width * .5f;
        ty = (360 - e->y) / scale() + out.height * .5f;
        touched = kind == 1 || kind == 2;
        lua_getglobal(vm.L, "touch_event");
        lua_pushinteger(vm.L, kind);
        lua_pushnumber(vm.L, tx);
        lua_pushnumber(vm.L, ty);
        invoke(env, 3);
        return 0;
    }
    int onDown(ocha_session env, ocha_event e) { return touch(env, e, 1); }
    int onCancel(ocha_session env, ocha_event e) { return touch(env, e, 4); }
    int onTouch(ocha_session env, ocha_event e) {
        if (!touched)
            touch(env, e, 1);
        else if (abs((e->x - 640) / scale() + out.width * .5f - tx) > 1 ||
                 abs((360 - e->y) / scale() + out.height * .5f - ty) > 1)
            touch(env, e, 2);
        return touch(env, e, 3);
    }
    int onFrame(ocha_session env, ocha_event e) {
        if (paused || failed || ended)
            return 0;
        if (isfinite(e->dt))
            elapsed += clamp(e->dt, 0.f, .1f) * 60.;
        while (elapsed >= 1) {
            elapsed -= 1;
            lua_getglobal(vm.L, "advance");
            lua_pushnumber(vm.L, 1. / 60);
            if (!invoke(env, 1))
                return 0;
        }
        lua_getglobal(vm.L, "render");
        if (!invoke(env, 0))
            return 0;
        return display(env);
    }
    int onSurface(ocha_session env, ocha_event e) {
        if (!out.attach(env, e->window, paused))
            return -1;
        return display(env);
    }
    int onPause(ocha_session env, ocha_event) {
        paused = true;
        touched = false;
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
} // namespace cocos2d
