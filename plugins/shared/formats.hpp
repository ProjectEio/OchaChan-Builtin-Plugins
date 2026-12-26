#pragma once
#include "ocha.h"
#include <initializer_list>
#include <span>
#include <new>
#include <type_traits>
#include <utility>

struct ModuleSpec {
    const char *id, *name;
    std::initializer_list<OchaDetector> detectors;
    std::span<const OchaDetector> pages{};
};

extern const ModuleSpec spec;

inline int ocha_register_spec(ocha_module_env env, ocha_exports out, ocha_stage_fn parse) {
    if (!ocha_valid_exports(out) || !out->id || strcmp(out->id, spec.id) ||
        ocha_on_parse(out, spec.name, parse))
        return -1;
    for (const auto &detector : spec.detectors)
        if (ocha_register_detector(env, detector)) return -1;
    for (const auto &page : spec.pages)
        if (ocha_register_detector(env, page)) return -1;
    return 0;
}

using InspectHeader = bool (*)(const unsigned char *, unsigned long long, const char **, unsigned *);
int ocha_index_game(ocha_session, InspectHeader = nullptr);

inline int ocha_register_index(ocha_module_env env, ocha_exports out) {
    return ocha_register_spec(env, out, [](ocha_session h) { return ocha_index_game(h); });
}

template <InspectHeader inspect>
int ocha_register_archive(ocha_module_env env, ocha_exports out) {
    return ocha_register_spec(env, out, [](ocha_session h) { return ocha_index_game(h, inspect); });
}

// The host owns one instance for each opened module. The hot path is a
// single indexed callback with a borrowed instance, with no singleton lookup.
template <class Player>
int ocha_register_player(ocha_module_env env, ocha_exports out) {
    if (ocha_register_spec(env, out, [](ocha_session s) {
            return static_cast<Player *>(s->instance)->onParse(s);
        })) return OCHA_API_ERROR;
    if (ocha_on_lifecycle(out, [](ocha_session) -> void * { return new (std::nothrow) Player(); },
                          [](void *p) { delete static_cast<Player *>(p); }))
        return OCHA_API_ERROR;
    if constexpr (requires(Player &p, ocha_session s) { p.onPrepare(s); })
        out->prepare = [](ocha_session s) { return static_cast<Player *>(s->instance)->onPrepare(s); };

    if constexpr (requires { Player::registerConfig(env); }) {
        if (Player::registerConfig(env) < 0) return OCHA_API_ERROR;
    } else if constexpr (requires(const Player &p) { p.stage.fillModeControl(); }) {
        using Renderer = std::remove_cvref_t<decltype(std::declval<const Player &>().stage)>;
        if (ocha_register_config(env, OCHA_UI_SCOPE_GLOBAL | OCHA_UI_SCOPE_CONTAINER,
                                 OCHA_UI_SLOT_DISPLAY, Renderer::defaultFillModeControl()) < 0)
            return OCHA_API_ERROR;
    } else if constexpr (requires(const Player &p) { p.output.gpu.fillModeControl(); }) {
        using Renderer = std::remove_cvref_t<decltype(std::declval<const Player &>().output.gpu)>;
        if (ocha_register_config(env, OCHA_UI_SCOPE_GLOBAL | OCHA_UI_SCOPE_CONTAINER,
                                 OCHA_UI_SLOT_DISPLAY, Renderer::defaultFillModeControl()) < 0)
            return OCHA_API_ERROR;
    } else if constexpr (requires(const Player &p) { p.out.gpu.fillModeControl(); }) {
        using Renderer = std::remove_cvref_t<decltype(std::declval<const Player &>().out.gpu)>;
        if (ocha_register_config(env, OCHA_UI_SCOPE_GLOBAL | OCHA_UI_SCOPE_CONTAINER,
                                 OCHA_UI_SLOT_DISPLAY, Renderer::defaultFillModeControl()) < 0)
            return OCHA_API_ERROR;
    } else if constexpr (requires(const Player &p) { p.gpu.fillModeControl(); }) {
        using Renderer = std::remove_cvref_t<decltype(std::declval<const Player &>().gpu)>;
        if (ocha_register_config(env, OCHA_UI_SCOPE_GLOBAL | OCHA_UI_SCOPE_CONTAINER,
                                 OCHA_UI_SLOT_DISPLAY, Renderer::defaultFillModeControl()) < 0)
            return OCHA_API_ERROR;
    }

#define OCHA_HOOK(kind, method)                                                                    \
    if constexpr (requires(Player &p, ocha_session s, ocha_event e) { p.method(s, e); })             \
        out->events[kind] = [](ocha_session s, ocha_event e) {                                      \
            return static_cast<Player *>(s->instance)->method(s, e);                               \
        }
    OCHA_HOOK(OCHA_START, onStart);
    OCHA_HOOK(OCHA_FRAME, onFrame);
    OCHA_HOOK(OCHA_TIMER, onTimer);
    OCHA_HOOK(OCHA_PAUSE, onPause);
    OCHA_HOOK(OCHA_RESUME, onResume);
    OCHA_HOOK(OCHA_STOP, onStop);
    OCHA_HOOK(OCHA_SURFACE, onSurface);
    OCHA_HOOK(OCHA_DOWN, onDown);
    OCHA_HOOK(OCHA_TOUCH, onTouch);
    OCHA_HOOK(OCHA_CANCEL, onCancel);
    OCHA_HOOK(OCHA_BACK, onBack);
    OCHA_HOOK(OCHA_INPUT, onInput);
    OCHA_HOOK(OCHA_CONFIG, onConfig);
#undef OCHA_HOOK
    return 0;
}
