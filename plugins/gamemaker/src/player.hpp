#pragma once
#include "runtime/native_output.hpp"
#include "runtime/bitmap.hpp"
#include "json_mini.hpp"
#include "../../../third_party/lua54/state.hpp"

namespace gamemaker {
using namespace ocha::playback;
struct Runtime {
    using Value = json_mini::Value;
    struct Label {
        string text;
        float x, y, size;
        u32 argb;
        int align;
    };
    lua54::State vm;
    ocha::runtime::Output out;
    map<string, Entry> files;
    vector<ocha::runtime::Bitmap> textures;
    size_t remaining = 16u << 20, budget = 0;
    vector<Label> labels;
    Bytes script;
    Value doc;
    int rate = 60;
    bool paused = false, failed = false, ended = false;
    double elapsed = 0;
    vector<int> buttons;
    static Runtime &self(lua_State *L) { return lua54::State::instance<Runtime>(L); }
    static Entry *lookup(lua_State *L) {
        size_t n;
        auto file = luaL_checklstring(L, 1, &n);
        if (n && (!ocha_valid_path_n(file, n) || n != strlen(file)))
            luaL_error(L, "invalid resource path");
        auto &r = self(L);
        auto it = r.files.find(file);
        return it == r.files.end() ? nullptr : &it->second;
    }
    // YYP and YY allow trailing commas. Preserve punctuation inside escaped string literals.
    bool parse(const Entry &e) {
        auto b = e.read(4u << 20);
        if (b.empty())
            return false;
        bool quoted = false;
        for (size_t i = 0; i < b.size(); i++) {
            if (quoted && b[i] == '\\') {
                ++i;
                continue;
            }
            if (b[i] == '"')
                quoted = !quoted;
            if (quoted || b[i] != ',')
                continue;
            auto j = i + 1;
            while (j < b.size() && isspace(b[j]))
                j++;
            if (j < b.size() && (b[j] == ']' || b[j] == '}'))
                b[i] = ' ';
        }
        doc = {};
        return json_mini::parse(string_view((char *)b.data(), b.size()), doc) &&
               doc.type == Value::Object;
    }
    static void push(lua_State *L, const Value &v) {
        if (!lua_checkstack(L, 4))
            luaL_error(L, "YY nesting limit");
        switch (v.type) {
        case Value::Object:
            lua_createtable(L, 0, int(v.obj.size()));
            for (auto &p : v.obj) {
                push(L, p.second);
                lua_setfield(L, -2, p.first.c_str());
            }
            break;
        case Value::Array:
            lua_createtable(L, int(v.arr.size()), 0);
            for (size_t i = 0; i < v.arr.size(); i++) {
                push(L, v.arr[i]);
                lua_seti(L, -2, i + 1);
            }
            break;
        case Value::String:
            lua_pushlstring(L, v.s.data(), v.s.size());
            break;
        case Value::Number:
            lua_pushnumber(L, v.n);
            break;
        case Value::Bool:
            lua_pushboolean(L, v.b);
            break;
        default:
            lua_pushnil(L);
        }
    }
    static int resource(lua_State *L) {
        auto &r = self(L);
        auto e = lookup(L);
        if (!e && lua_toboolean(L, 2))
            return 0;
        if (!e || !r.parse(*e))
            return luaL_error(L, "missing or malformed YY %s", lua_tostring(L, 1));
        push(L, r.doc);
        return 1;
    }
    static int source(lua_State *L) {
        auto &r = self(L);
        auto e = lookup(L);
        if (!e || (r.script = e->read(1u << 20)).empty())
            return luaL_error(L, "missing GML %s", lua_tostring(L, 1));
        auto &b = r.script;
        auto p = b.size() >= 3 && !memcmp(b.data(), "\xef\xbb\xbf", 3) ? 3 : 0;
        lua_pushlstring(L, (char *)b.data() + p, b.size() - p);
        return 1;
    }
    static int viewport(lua_State *L) {
        auto &r = self(L);
        auto w = luaL_checkinteger(L, 1), h = luaL_checkinteger(L, 2),
             fps = luaL_checkinteger(L, 3);
        if (fps < 1 || fps > 240 || w < 1 || h < 1 || w > 4096 || h > 4096 || w * h > 8388608 ||
            !r.out.resize(w, h))
            return luaL_error(L, "invalid room settings");
        r.rate = int(fps);
        return 0;
    }
    static int texture(lua_State *L) {
        auto &r = self(L);
        auto e = lookup(L);
        if (!e || r.textures.size() >= 4096 ||
            !r.textures.emplace_back().decode(e->read(16u << 20), r.remaining))
            return luaL_error(L, "invalid frame %s", lua_tostring(L, 1));
        lua_pushinteger(L, r.textures.size() - 1);
        return 1;
    }
    static int background(lua_State *L) {
        auto &r = self(L);
        r.budget = 32u << 20;
        r.labels.clear();
        r.ended = lua_toboolean(L, 2);
        fill(r.out.pixels.begin(), r.out.pixels.end(), u32(luaL_checkinteger(L, 1)));
        return 0;
    }
    static int paint(lua_State *L) {
        auto &r = self(L);
        auto i = size_t(luaL_checkinteger(L, 1));
        if (i >= r.textures.size() ||
            !r.textures[i].paint(r.out.pixels.data(), r.out.width, r.out.height,
                                 luaL_checknumber(L, 2), luaL_checknumber(L, 3),
                                 luaL_checknumber(L, 4), luaL_checknumber(L, 5),
                                 luaL_checknumber(L, 6), r.budget, u32(luaL_checkinteger(L, 7))))
            return luaL_error(L, "sprite drawing limit");
        return 0;
    }
    static int caption(lua_State *L) {
        auto &r = self(L);
        size_t n;
        auto s = luaL_checklstring(L, 1, &n);
        auto x = luaL_checknumber(L, 2), y = luaL_checknumber(L, 3), size = luaL_checknumber(L, 4);
        u32 c = u32(luaL_checkinteger(L, 5));
        int a = int(luaL_checkinteger(L, 6));
        if (n > 4096 || r.labels.size() > 128 ||
            !(abs(x) < 100000 && abs(y) < 100000 && size > 0 && size < 1024))
            return luaL_error(L, "invalid draw_text");
        r.labels.push_back({string(s, n), float(x), float(y), float(size),
                            0xff000000 | (c & 0xff00) | ((c & 255) << 16) | ((c >> 16) & 255), a});
        return 0;
    }
    int onParse(ocha_session env) {
        string entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!lower(entry).ends_with(".yyp"))
            return ocha_index_only(env, "需要带 GML 源码的 GameMaker 工程");
        auto prefix = entry.substr(0, entry.rfind('/') + 1);
        for (auto ext : {".yyp", ".yy", ".gml", ".png"}) {
            auto list = ocha_list_files(env, ext);
            char name[1025];
            while (ocha_next_path(&list, name, sizeof(name)) > 0) {
                if (!string_view(name).starts_with(prefix) || !ocha_valid_path(name))
                    continue;
                if (files.size() > 65536)
                    return ocha_index_only(env, "GameMaker 工程文件过多");
                string path = string(ocha_data_dir(env)) + "/" + name;
                auto len = fileSize(path);
                if (len && len <= 16u << 20)
                    files.emplace(name == entry ? "" : name + prefix.size(),
                                  Entry{path, 0, u32(len)});
            }
        }
        static const luaL_Reg api[] = {{"source", source},         {"resource", resource},
                                       {"viewport", viewport},     {"texture", texture},
                                       {"background", background}, {"caption", caption},
                                       {"paint", paint},           {nullptr, nullptr}};
        static constexpr char runner[] =
#include "gml.inc"
#include "room.inc"
            ;
        if (!vm.start(this, api, "@GameMaker", runner, sizeof(runner) - 1) ||
            (textures.empty() && labels.empty()))
            return ocha_index_only(env, ("GameMaker " + vm.error).c_str());
        ocha_set(env, OCHA_FIELD_RUNTIME, "GameMaker Room / GML");
        return OCHA_READY;
    }
    int display(ocha_session env) {
        out.present();
        float s = min(1280.f / out.width, 720.f / out.height);
        for (auto &t : labels) {
            float x = 640 + (t.x - out.width * .5f) * s;
            if (t.align == 2)
                x -= t.text.size() * t.size * .5f * s;
            ocha_draw_text(env, t.align == 1, x, 360 + (t.y - out.height * .5f) * s, s * t.size,
                           out.width * s, t.argb, t.text.c_str());
        }
        return ocha_request_frames(env, !paused && !failed && !ended);
    }
    int onStart(ocha_session env, ocha_event) {
        if (!out.attach(env, ocha_window(env), false))
            return -1;
        static const pair<int, const char *> codes[] = {
            {37, "ArrowLeft"}, {38, "ArrowUp"}, {39, "ArrowRight"}, {40, "ArrowDown"},
            {32, "Space"},     {13, "Enter"},   {27, "Escape"},     {87, "KeyW"},
            {83, "KeyS"},      {65, "KeyA"},    {68, "KeyD"},       {90, "KeyZ"},
            {88, "KeyX"}};
        vector<OchaControl> controls;
        for (auto [k, code] : codes) {
            auto label = k >= 65 ? code + 3 : code;
            buttons.push_back(k);
            ocha_input(env, k + 30, OCHA_DEV_KEY, code, label);
            controls.push_back(ocha_button(k + 30, label));
        }
        ocha_ui(env, controls.data(), unsigned(controls.size()));
        return display(env);
    }
    bool invoke(ocha_session env, int n) {
        if (vm.call(n))
            return true;
        failed = true;
        ocha_notify(env, OCHA_NOTICE_MESSAGE, ("GameMaker 执行中止 " + vm.error).c_str());
        ocha_request_frames(env, false);
        return false;
    }
    int onInput(ocha_session env, ocha_event e) {
        int k = e->action - 30;
        if (paused || failed || ended || find(buttons.begin(), buttons.end(), k) == buttons.end())
            return 0;
        lua_getglobal(vm.L, "input_event");
        lua_pushinteger(vm.L, k);
        lua_pushboolean(vm.L, e->phase == OCHA_PHASE_DOWN);
        invoke(env, 2);
        return 0;
    }
    int onFrame(ocha_session env, ocha_event e) {
        if (paused || failed || ended)
            return 0;
        if (isfinite(e->dt))
            elapsed += clamp(e->dt, 0.f, .1f) * rate;
        while (elapsed >= 1) {
            elapsed -= 1;
            lua_getglobal(vm.L, "step");
            if (!invoke(env, 0))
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
        if (!failed) {
            lua_getglobal(vm.L, "release_keys");
            invoke(env, 0);
        }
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
} // namespace gamemaker
