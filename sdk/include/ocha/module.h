#ifndef OCHA_MODULE_H
#define OCHA_MODULE_H

#include "detector.h"

static inline int ocha_valid_module_env(ocha_module_env env) {
    return env && env->abi == OCHA_ABI && env->size >= sizeof(OchaModuleEnv) && env->add_detector;
}
static inline int ocha_valid_exports(ocha_exports exports) {
    return exports && exports->abi == OCHA_ABI && exports->size >= sizeof(OchaPlugin);
}

static inline int ocha_on_parse(ocha_exports out, const char *runtime, ocha_stage_fn parse) {
    if (!ocha_valid_exports(out) || out->kind != OCHA_ENGINE || out->parse || !runtime ||
        !*runtime || !parse)
        return OCHA_API_ERROR;
    out->runtime = runtime;
    out->parse = parse;
    return 0;
}
static inline int ocha_on_event(ocha_exports out, int type, ocha_event_fn handler) {
    if (!ocha_valid_exports(out) || (out->kind != OCHA_ENGINE && out->kind != OCHA_EXTENSION) ||
        type <= 0 || type >= OCHA_EVENT_COUNT || !handler || out->events[type])
        return OCHA_API_ERROR;
    out->events[type] = handler;
    return 0;
}
static inline int ocha_on_start(ocha_exports out, ocha_event_fn fn) {
    return ocha_on_event(out, OCHA_START, fn);
}
static inline int ocha_on_frame(ocha_exports out, ocha_event_fn fn) {
    return ocha_on_event(out, OCHA_FRAME, fn);
}
static inline int ocha_on_surface(ocha_exports out, ocha_event_fn fn) {
    return ocha_on_event(out, OCHA_SURFACE, fn);
}
static inline int ocha_on_pause(ocha_exports out, ocha_event_fn fn) {
    return ocha_on_event(out, OCHA_PAUSE, fn);
}
static inline int ocha_on_resume(ocha_exports out, ocha_event_fn fn) {
    return ocha_on_event(out, OCHA_RESUME, fn);
}
static inline int ocha_on_stop(ocha_exports out, ocha_event_fn fn) {
    return ocha_on_event(out, OCHA_STOP, fn);
}
static inline int ocha_on_input(ocha_exports out, ocha_event_fn fn) {
    return ocha_on_event(out, OCHA_INPUT, fn);
}
static inline int ocha_on_config(ocha_exports out, ocha_event_fn fn) {
    return ocha_on_event(out, OCHA_CONFIG, fn);
}
static inline int ocha_on_touch(ocha_exports out, ocha_event_fn fn) {
    return ocha_on_event(out, OCHA_TOUCH, fn);
}
static inline int ocha_on_timer(ocha_exports out, ocha_event_fn fn) {
    return ocha_on_event(out, OCHA_TIMER, fn);
}
static inline int ocha_on_back(ocha_exports out, ocha_event_fn fn) {
    return ocha_on_event(out, OCHA_BACK, fn);
}
static inline int ocha_on_down(ocha_exports out, ocha_event_fn fn) {
    return ocha_on_event(out, OCHA_DOWN, fn);
}
static inline int ocha_on_cancel(ocha_exports out, ocha_event_fn fn) {
    return ocha_on_event(out, OCHA_CANCEL, fn);
}
static inline int ocha_on_prepare(ocha_exports out, ocha_stage_fn prepare) {
    if (!ocha_valid_exports(out) || out->kind != OCHA_ENGINE || out->prepare || !prepare)
        return OCHA_API_ERROR;
    out->prepare = prepare;
    return 0;
}
static inline int ocha_on_lifecycle(ocha_exports out, void *(*create)(const OchaHost *),
                                    void (*destroy)(void *)) {
    if (!ocha_valid_exports(out) || out->create || out->destroy || !create || !destroy)
        return OCHA_API_ERROR;
    out->create = create;
    out->destroy = destroy;
    return 0;
}

static inline int ocha_on_text(ocha_exports out, const char *(*text)(const char *)) {
    if (!ocha_valid_exports(out) || out->kind != OCHA_EXTENSION || !text || out->text)
        return OCHA_API_ERROR;
    out->text = text;
    return 0;
}

static inline int ocha_register_detector(ocha_module_env env, OchaDetector detector) {
    if (!ocha_valid_module_env(env) || !ocha_valid_detector(&detector))
        return OCHA_API_ERROR;
    return env->add_detector(env->context, &detector);
}

#if defined(_WIN32)
#define OCHA_EXPORT __declspec(dllexport)
#elif defined(__GNUC__) || defined(__clang__)
#define OCHA_EXPORT __attribute__((visibility("default")))
#else
#define OCHA_EXPORT
#endif

#ifdef __cplusplus
#define OCHA_C_LINKAGE extern "C"
#else
#define OCHA_C_LINKAGE
#endif

/* The array initializer requires a literal ID even outside the packaging tools. */
#define OCHA_MODULE(module_id, module_kind, init)                                                 \
    OCHA_C_LINKAGE OCHA_EXPORT int ocha_module_register(const OchaModuleEnv *env,                 \
                                                        OchaPlugin *out) {                        \
        static const char ocha_id[] = module_id;                                                 \
        OchaPlugin value = {OCHA_ABI, sizeof(OchaPlugin), module_kind, ocha_id, 0, 0, 0, {0},     \
                            0,        0,                  0};                                     \
        if (!out || !ocha_valid_module_env(env))                                                  \
            return OCHA_API_ERROR;                                                                \
        if (init(env, &value) != 0)                                                               \
            return OCHA_API_ERROR;                                                                \
        *out = value;                                                                             \
        return 0;                                                                                 \
    }

#endif
