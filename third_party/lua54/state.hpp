#pragma once
// Local embedding helper for this stripped-down Lua library. No filesystem, package loader,
// OS, debug library or bytecode input. Each owner creates a private state and supplies bindings.
extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}
#include <algorithm>
#include <cstdlib>
#include <chrono>
#include <string>
namespace lua54 {
class State {
    using Clock = std::chrono::steady_clock;
    size_t used = 0;
    int ticks = 0;
    Clock::time_point until;
    void *owner = nullptr;
    static void *allocate(void *ctx, void *ptr, size_t old, size_t n) {
        auto &s = *static_cast<State *>(ctx);
        if (!ptr)
            old = 0;
        if (!n) {
            s.used -= old;
            std::free(ptr);
            return nullptr;
        }
        if (n > (48u << 20) - s.used + old)
            return nullptr;
        auto p = std::realloc(ptr, n);
        if (p)
            s.used = s.used - old + n;
        return p;
    }
    static State &state(lua_State *L) {
        void *ctx;
        lua_getallocf(L, &ctx);
        return *static_cast<State *>(ctx);
    }
    static void count(lua_State *L, lua_Debug *) {
        auto &s = state(L);
        if (--s.ticks <= 0 || Clock::now() > s.until)
            luaL_error(L, "script budget exceeded");
    }
    static int checkBudget(lua_State *L) {
        auto &s = state(L);
        if (s.ticks <= 0 || Clock::now() > s.until)
            return luaL_error(L, "script budget exceeded");
        return 0;
    }
    static int trace(lua_State *L) {
        luaL_traceback(L, L, luaL_optstring(L, 1, nullptr), 1);
        return 1;
    }
    static int open(lua_State *L) {
        const luaL_Reg libs[] = {{"_G", luaopen_base},       {"math", luaopen_math},
                                 {"string", luaopen_string}, {"table", luaopen_table},
                                 {"utf8", luaopen_utf8},     {nullptr, nullptr}};
        for (auto &lib : libs)
            if (lib.name) {
                luaL_requiref(L, lib.name, lib.func, 1);
                lua_pop(L, 1);
            }
        for (auto name : {"loadfile", "dofile", "collectgarbage"}) {
            lua_pushnil(L);
            lua_setglobal(L, name);
        }
        lua_pushcfunction(L, checkBudget);
        lua_setglobal(L, "check_budget");
        lua_pushcfunction(L, trace);
        lua_setglobal(L, "traceback");
        lua_getglobal(L, "string");
        lua_pushnil(L);
        lua_setfield(L, -2, "dump");
        lua_pop(L, 1);
        return 0;
    }
    bool status(int code) {
        if (code == LUA_OK)
            return true;
        auto msg = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : nullptr;
        error = msg ? std::string(msg, std::min<size_t>(512, lua_rawlen(L, -1))) : "Lua error";
        lua_settop(L, 0);
        return false;
    }

  public:
    lua_State *L = nullptr;
    std::string error;
    State() = default;
    State(const State &) = delete;
    ~State() {
        if (L)
            lua_close(L);
    }
    template <class T> static T &instance(lua_State *L) {
        return *static_cast<T *>(state(L).owner);
    }
    bool start(void *context, const luaL_Reg *registry, const char *name, const char *chunk,
               size_t size) {
        if (L)
            lua_close(L);
        owner = context;
        L = lua_newstate(allocate, this);
        if (!L)
            return false;
        lua_pushcfunction(L, open);
        if (!status(lua_pcall(L, 0, 0, 0)))
            return false;
        for (auto r = registry; r->name; r++) {
            lua_pushcfunction(L, r->func);
            lua_setglobal(L, r->name);
        }
        return status(luaL_loadbufferx(L, chunk, size, name, "t")) && call(0, true);
    }
    bool call(int nargs, bool boot = false) {
        ticks = boot ? 5000 : 500;
        until = Clock::now() + std::chrono::milliseconds(boot ? 3000 : 200);
        lua_sethook(L, count, LUA_MASKCOUNT, 10000);
        int result = lua_pcall(L, nargs, 0, 0);
        lua_sethook(L, nullptr, 0, 0);
        return status(result);
    }
};
} // namespace lua54
