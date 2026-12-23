#pragma once
#include "database.hpp"
#include "../vendor/duktape/duktape.h"

namespace srpgstudio {
// Read-only scene descriptions are copied into the individual interpreter.
// Mutable simulation state belongs to this scene session and is replayed with it.
// clang-format off
inline constexpr char sceneBindings[] =
#include "scene.inc"
;
// clang-format on

inline void pushCell(duk_context *ctx, u32 index, u32 value) {
    duk_push_uint(ctx, value);
    duk_put_prop_index(ctx, -2, index);
}
inline void pushCell(duk_context *ctx, u32 index, const string &value) {
    duk_push_lstring(ctx, value.data(), value.size());
    duk_put_prop_index(ctx, -2, index);
}
inline void pushConditions(duk_context *ctx, const vector<array<u32, 3>> &items) {
    duk_push_array(ctx);
    u32 i = 0;
    for (auto &cond : items)
        for (auto v : cond)
            pushCell(ctx, i++, v);
}
inline void pushEvent(duk_context *ctx, const Database::Event &e) {
    duk_push_array(ctx);
    pushCell(ctx, 0, e.id);
    pushCell(ctx, 1, e.kind);
    pushCell(ctx, 2, e.enabled);
    pushCell(ctx, 3, e.name);
    pushCell(ctx, 4, e.turn);
    pushCell(ctx, 5, e.comparison);
    pushConditions(ctx, e.conditions);
    duk_put_prop_index(ctx, -2, 6);
    duk_push_array(ctx);
    u32 k = 0;
    for (auto &a : e.actions) {
        duk_push_array(ctx);
        pushCell(ctx, 0, a.code);
        pushCell(ctx, 1, a.label);
        pushCell(ctx, 2, a.script);
        for (u32 z = 0; z < a.args.size(); ++z)
            pushCell(ctx, z + 3, a.args[z]);
        duk_put_prop_index(ctx, -2, k++);
    }
    duk_put_prop_index(ctx, -2, 7);

    pushCell(ctx, 8, e.unitType);
}
inline void pushUnit(duk_context *ctx, const Database::Unit &u) {
    duk_push_array(ctx);
    pushCell(ctx, 0, u.id);
    pushCell(ctx, 1, u.name);
    pushCell(ctx, 2, u.description);
    pushCell(ctx, 3, u.x);
    pushCell(ctx, 4, u.y);
    pushCell(ctx, 5, u.level);
    pushCell(ctx, 6, u.type);
    pushCell(ctx, 7, u.importance);
    pushCell(ctx, 8, u.custom);
    for (u32 i = 0; i < u.values.size(); ++i)
        pushCell(ctx, 9 + i, u.values[i]);
    for (u32 i = 0; i < u.items.size(); ++i)
        pushCell(ctx, 30 + i, u.items[i]);
    pushCell(ctx, 50, u.jobId);
    pushCell(ctx, 51, u.sprite);
    pushCell(ctx, 52, u.face);
    duk_push_array(ctx);
    u32 i = 0;
    for (auto &e : u.events) {
        pushEvent(ctx, e);
        duk_put_prop_index(ctx, -2, i++);
    }
    duk_put_prop_index(ctx, -2, 53);
    pushConditions(ctx, u.patterns);
    duk_put_prop_index(ctx, -2, 54);
}
inline void pushEvents(duk_context *ctx, const Database::MapInfo &m) {
    duk_push_array(ctx);
    u32 i = 0;
    for (auto &group : m.events) {
        duk_push_array(ctx);
        u32 j = 0;
        for (auto &e : group) {
            pushEvent(ctx, e);
            duk_put_prop_index(ctx, -2, j++);
        }
        duk_put_prop_index(ctx, -2, i++);
    }
}
inline void pushSwitches(duk_context *ctx, const vector<Database::Switch> &rows) {
    duk_push_array(ctx);
    u32 i = 0;
    for (auto &v : rows) {
        duk_push_array(ctx);
        pushCell(ctx, 0, v.id);
        pushCell(ctx, 1, v.name);
        pushCell(ctx, 2, v.description);
        pushCell(ctx, 3, v.value);
        duk_put_prop_index(ctx, -2, i++);
    }
}
inline void installSession(duk_context *ctx, const Database &db, duk_c_function query,
                           duk_c_function picture) {
    duk_push_heap_stash(ctx);
    duk_eval_lstring(ctx, sceneBindings, sizeof(sceneBindings) - 1);
    duk_get_global_string(ctx, "root");
    duk_push_object(ctx);
    duk_push_c_function(ctx, query, 2);
    duk_set_magic(ctx, -1, 27);
    duk_put_prop_string(ctx, -2, "focus");
    duk_push_c_function(ctx, query, 1);
    duk_set_magic(ctx, -1, 26);
    duk_put_prop_string(ctx, -2, "interruption");
    duk_push_c_function(ctx, query, 0);
    duk_set_magic(ctx, -1, 24);
    duk_put_prop_string(ctx, -2, "hasSaveFolder");
    duk_push_c_function(ctx, query, 1);
    duk_set_magic(ctx, -1, 25);
    duk_put_prop_string(ctx, -2, "readText");
    duk_push_c_function(ctx, picture, 2);
    duk_set_magic(ctx, -1, 11);
    duk_put_prop_string(ctx, -2, "picture");
    duk_push_array(ctx);
    u32 resourceIndex = 0;
    for (auto &r : db.resources) {
        duk_push_array(ctx);
        pushCell(ctx, 0, r.group);
        pushCell(ctx, 1, r.id);
        pushCell(ctx, 2, r.format);
        pushCell(ctx, 3, r.name);
        duk_put_prop_index(ctx, -2, resourceIndex++);
    }
    duk_put_prop_string(ctx, -2, "resources");
    duk_push_array(ctx);
    resourceIndex = 0;
    for (auto &t : db.terrain) {
        duk_push_array(ctx);
        pushCell(ctx, 0, t.id);
        pushCell(ctx, 1, t.width);
        pushCell(ctx, 2, t.name);
        duk_push_array(ctx);
        for (u32 i = 0; i < t.cells.size(); i++)
            pushCell(ctx, i, t.cells[i]);
        duk_put_prop_index(ctx, -2, 3);
        duk_push_array(ctx);
        u32 j = 0;
        for (auto &r : t.records) {
            duk_push_array(ctx);
            pushCell(ctx, 0, r.id);
            pushCell(ctx, 1, r.name);
            pushCell(ctx, 2, r.description);
            pushCell(ctx, 3, r.custom);
            for (u32 i = 0; i < 4; i++)
                pushCell(ctx, i + 4, r.stats[i]);
            duk_put_prop_index(ctx, -2, j++);
        }
        duk_put_prop_index(ctx, -2, 4);
        duk_put_prop_index(ctx, -2, resourceIndex++);
    }
    duk_put_prop_string(ctx, -2, "terrain");
    duk_push_array(ctx);
    resourceIndex = 0;
    for (auto &r : db.labels) {
        duk_push_array(ctx);
        pushCell(ctx, 0, r.first);
        pushCell(ctx, 1, r.second);
        duk_put_prop_index(ctx, -2, resourceIndex++);
    }
    duk_put_prop_string(ctx, -2, "labels");
    duk_push_array(ctx);
    resourceIndex = 0;
    for (u32 i = 0; i < 3; i++)
        for (auto &r : db.aliases[i]) {
            duk_push_array(ctx);
            pushCell(ctx, 0, i);
            pushCell(ctx, 1, r.key);
            pushCell(ctx, 2, r.id);
            pushCell(ctx, 3, r.group);
            duk_put_prop_index(ctx, -2, resourceIndex++);
        }
    duk_put_prop_string(ctx, -2, "aliases");
    duk_push_uint(ctx, db.start);
    duk_put_prop_string(ctx, -2, "start");
    duk_push_array(ctx);
    if (db.menusReady)
        for (size_t i = 0; i < db.menus.size(); ++i) {
            duk_push_array(ctx);
            u32 j = 0;
            for (auto &r : db.menus[i]) {
                duk_push_array(ctx);
                pushCell(ctx, 0, r.name);
                pushCell(ctx, 1, r.action);
                pushCell(ctx, 2, r.visible);
                duk_put_prop_index(ctx, -2, j++);
            }
            duk_put_prop_index(ctx, -2, u32(i));
        }
    duk_put_prop_string(ctx, -2, "menus");
    duk_push_array(ctx);
    u32 n = 0;
    for (auto &s : db.styles) {
        duk_push_array(ctx);
        pushCell(ctx, 0, s.key);
        pushCell(ctx, 1, s.font);
        pushCell(ctx, 2, s.color);
        pushCell(ctx, 3, s.option);
        pushCell(ctx, 4, s.image);
        pushCell(ctx, 5, s.group);
        duk_put_prop_index(ctx, -2, n++);
    }
    duk_put_prop_string(ctx, -2, "styles");
    pushSwitches(ctx, db.globals);
    duk_put_prop_string(ctx, -2, "globals");
    duk_push_array(ctx);
    n = 0;
    for (auto &d : db.difficulties) {
        duk_push_array(ctx);
        pushCell(ctx, 0, d.id);
        pushCell(ctx, 1, d.name);
        pushCell(ctx, 2, d.text);
        pushCell(ctx, 3, d.map);
        pushConditions(ctx, d.conditions);
        duk_put_prop_index(ctx, -2, 4);
        duk_put_prop_index(ctx, -2, n++);
    }
    duk_put_prop_string(ctx, -2, "difficulties");
    duk_push_array(ctx);
    n = 0;
    for (auto &u : db.players) {
        pushUnit(ctx, u);
        duk_put_prop_index(ctx, -2, n++);
    }
    duk_put_prop_string(ctx, -2, "players");
    duk_push_array(ctx);
    n = 0;
    for (auto &j : db.jobs) {
        duk_push_array(ctx);
        pushCell(ctx, 0, j.id);
        pushCell(ctx, 1, j.name);
        pushCell(ctx, 2, j.description);
        for (u32 i = 0; i < 11; i++) {
            pushCell(ctx, 3 + i, j.bonus[i]);
            pushCell(ctx, 14 + i, j.growth[i]);
            pushCell(ctx, 25 + i, j.maximum[i]);
        }
        duk_put_prop_index(ctx, -2, n++);
    }
    duk_put_prop_string(ctx, -2, "jobs");
    duk_push_array(ctx);
    n = 0;
    for (auto &m : db.maps) {
        duk_push_array(ctx);
        pushCell(ctx, 0, m.id);
        pushCell(ctx, 1, m.name);
        pushCell(ctx, 2, m.text);
        pushCell(ctx, 3, m.width);
        pushCell(ctx, 4, m.height);
        pushCell(ctx, 5, m.chapter);
        pushCell(ctx, 6, m.custom);
        pushCell(ctx, 7, m.type);
        pushCell(ctx, 8, m.setup);
        pushCell(ctx, 9, m.scroll);
        duk_push_array(ctx);
        for (u32 i = 0; i < m.positions.size(); ++i)
            pushCell(ctx, i, m.positions[i]);
        duk_put_prop_index(ctx, -2, 10);
        size_t extent = m.base.size() * sizeof(u32);
        auto buf = static_cast<u8 *>(duk_push_fixed_buffer(ctx, extent * 2));
        memcpy(buf, m.base.data(), extent);
        memcpy(buf + extent, m.overlay.data(), extent);
        duk_push_buffer_object(ctx, -1, 0, extent * 2, DUK_BUFOBJ_UINT32ARRAY);
        duk_remove(ctx, -2);
        duk_put_prop_index(ctx, -2, 14);
        for (u32 i = 0; i < 7; i++)
            pushCell(ctx, 15 + i, m.music[i]);
        if (m.hasRoster) {
            duk_push_array(ctx);
            u32 k = 0;
            for (auto &team : m.units) {
                duk_push_array(ctx);
                u32 j = 0;
                for (auto &u : team) {
                    pushUnit(ctx, u);
                    duk_put_prop_index(ctx, -2, j++);
                }
                duk_put_prop_index(ctx, -2, k++);
            }
            duk_put_prop_index(ctx, -2, 11);
            pushSwitches(ctx, m.switches);
            duk_put_prop_index(ctx, -2, 12);
            if (m.hasEvents) {
                pushEvents(ctx, m);
                duk_put_prop_index(ctx, -2, 13);
            }
        }
        duk_put_prop_index(ctx, -2, n++);
    }
    duk_put_prop_string(ctx, -2, "maps");
    duk_push_global_object(ctx);
    duk_call(ctx, 3);
    duk_put_prop_string(ctx, -2, "session");
    duk_pop(ctx);
}
inline int sessionTransition(duk_context *ctx, int stage = -1) {
    duk_push_heap_stash(ctx);
    duk_get_prop_string(ctx, -1, "session");
    duk_push_int(ctx, stage);
    duk_call(ctx, 1);
    int result = duk_require_int(ctx, -1);
    duk_pop_2(ctx);
    return result;
}
} // namespace srpgstudio
