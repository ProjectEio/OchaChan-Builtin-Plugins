#ifndef OCHA_SESSION_H
#define OCHA_SESSION_H

#include "detector.h"
#include <string.h>

static inline int ocha_valid_session(ocha_session s) {
    return s && s->abi == OCHA_ABI && s->size >= sizeof(OchaHost);
}
#define OCHA_HAS_CB(s, f) (ocha_valid_session(s) && (s)->f)

static inline const char *ocha_field_name(OchaField field) {
    static const char *const kNames[OCHA_FIELD_COUNT] = {
        "entry",   "binary", "metadata", "runtime", "format",
        "version", "title",  "tools",    "reason",  "stage",
        "cover",
    };
    return (unsigned)field < (unsigned)OCHA_FIELD_COUNT ? kNames[field] : NULL;
}
static inline const char *ocha_notice_name(OchaNotice notice) {
    static const char *const kNames[OCHA_NOTICE_COUNT] = {
        "message", "timer",     "modal",   "fullscreen", "animating",
        "local_web", "ready",   "open_player", "surface_size", "close_game", "haptic",
    };
    return (unsigned)notice < (unsigned)OCHA_NOTICE_COUNT ? kNames[notice] : NULL;
}

static inline const char *ocha_data_dir(ocha_session s) {
    return ocha_valid_session(s) && s->data_dir ? s->data_dir : "";
}
static inline const char *ocha_save_dir(ocha_session s) {
    return ocha_valid_session(s) && s->save_dir ? s->save_dir : "";
}
static inline const char *ocha_plugin_dir(ocha_session s) {
    return ocha_valid_session(s) && s->plugin_dir ? s->plugin_dir : "";
}
static inline const char *ocha_lib_dir(ocha_session s) {
    return ocha_valid_session(s) && s->lib_dir ? s->lib_dir : "";
}
static inline void *ocha_window(ocha_session s) {
    return ocha_valid_session(s) ? s->window : NULL;
}
static inline unsigned ocha_view_width(ocha_session s) {
    return ocha_valid_session(s) ? s->view_width : 0;
}
static inline unsigned ocha_view_height(ocha_session s) {
    return ocha_valid_session(s) ? s->view_height : 0;
}
static inline int ocha_has_capability(ocha_session s, OchaCapability cap) {
    if ((unsigned)cap >= (unsigned)OCHA_CAP_COUNT || !OCHA_HAS_CB(s, has_capability))
        return 0;
    return s->has_capability(s->context, cap) ? 1 : 0;
}

/* Import-time basename or suffix lookup. An empty string matches extensionless files.
   Returns NULL if unsupported, "" if no matches, or a borrowed '\n'-delimited list. */
static inline const char *ocha_list_files(ocha_session s, const char *name_or_suffix) {
    if (!name_or_suffix || !OCHA_HAS_CB(s, list_files))
        return NULL;
    size_t len = strlen(name_or_suffix);
    if (len > OCHA_MAX_FILENAME || strpbrk(name_or_suffix, "/\\:\t\r\n") ||
        !strcmp(name_or_suffix, ".") || !strcmp(name_or_suffix, ".."))
        return NULL;
    return s->list_files(s->context, name_or_suffix);
}

static inline int ocha_next_path(const char **list, char *out, size_t capacity) {
    if (!list || !*list || !out || !capacity)
        return OCHA_API_ERROR;
    const char *begin = *list, *end = begin;
    while (*end && *end != '\n')
        ++end;
    *list = *end ? end + 1 : end;
    size_t n = (size_t)(end - begin);
    if (n >= capacity)
        return OCHA_API_ERROR;
    for (size_t i = 0; i < n; ++i)
        out[i] = begin[i];
    out[n] = 0;
    return n != 0;
}

static inline const char *ocha_get(ocha_session s, OchaField field) {
    if ((unsigned)field >= (unsigned)OCHA_FIELD_COUNT || !OCHA_HAS_CB(s, get_field))
        return "";
    const char *value = s->get_field(s->context, field);
    return value ? value : "";
}
static inline int ocha_set(ocha_session s, OchaField field, const char *value) {
    if ((unsigned)field >= (unsigned)OCHA_FIELD_COUNT || field == OCHA_FIELD_STAGE ||
        !OCHA_HAS_CB(s, set_field))
        return OCHA_API_ERROR;
    return s->set_field(s->context, field, value ? value : "");
}

/* Atomically validate and assign all launch fields. */
static inline int ocha_set_entry(ocha_session s, const char *path, const char *runtime,
                                 const char *format, const char *metadata) {
    if (!path || !*path || !runtime || !*runtime || !format || !*format || !metadata ||
        !OCHA_HAS_CB(s, set_field))
        return OCHA_API_ERROR;
    if (ocha_set(s, OCHA_FIELD_ENTRY, path) || ocha_set(s, OCHA_FIELD_RUNTIME, runtime) ||
        ocha_set(s, OCHA_FIELD_FORMAT, format) || ocha_set(s, OCHA_FIELD_METADATA, metadata))
        return OCHA_API_ERROR;
    return 0;
}

static inline int ocha_index_only(ocha_session s, const char *reason) {
    return ocha_set(s, OCHA_FIELD_REASON, reason) ? OCHA_API_ERROR : OCHA_INDEX_ONLY;
}

static inline int ocha_notify(ocha_session s, OchaNotice notice, const char *value) {
    if ((unsigned)notice >= (unsigned)OCHA_NOTICE_COUNT || !OCHA_HAS_CB(s, notify))
        return OCHA_API_ERROR;
    s->notify(s->context, notice, value ? value : "");
    return 0;
}
/* Request the platform player for this engine from its start handler. */
static inline int ocha_open_player(ocha_session s, const char *entry) {
    if (!ocha_valid_path(entry)) return OCHA_API_ERROR;
    return ocha_notify(s, OCHA_NOTICE_OPEN_PLAYER, entry);
}
static inline int ocha_request_frames(ocha_session s, int enabled) {
    return ocha_notify(s, OCHA_NOTICE_ANIMATING, enabled ? "1" : "0");
}
static inline int ocha_set_font(ocha_session s, const char *file, unsigned long long offset,
                                unsigned length) {
    if (!file || !OCHA_HAS_CB(s, set_font))
        return OCHA_API_ERROR;
    s->set_font(s->context, file, offset, length);
    return 0;
}
static inline int ocha_draw_text(ocha_session s, int centered, float x, float y, float size,
                                 float max_w, unsigned argb, const char *text) {
    if (!text || !OCHA_HAS_CB(s, draw_text))
        return OCHA_API_ERROR;
    s->draw_text(s->context, centered, x, y, size, max_w, argb, text);
    return 0;
}
static inline const char *ocha_lib_path(ocha_session s, const char *name) {
    return name && OCHA_HAS_CB(s, lib_path) ? s->lib_path(s->context, name) : NULL;
}
static inline void *ocha_lib_open(ocha_session s, const char *name) {
    if (!name || !OCHA_HAS_CB(s, lib_open) || !s->lib_close)
        return NULL;
    return s->lib_open(s->context, name);
}
static inline void *ocha_lib_sym(ocha_session s, void *lib, const char *symbol) {
    if (!lib || !symbol || !OCHA_HAS_CB(s, lib_sym))
        return NULL;
    return s->lib_sym(s->context, lib, symbol);
}
static inline void ocha_lib_close(ocha_session s, void *lib) {
    if (lib && OCHA_HAS_CB(s, lib_close))
        s->lib_close(s->context, lib);
}
static inline void *ocha_instance(ocha_session s) {
    return ocha_valid_session(s) ? s->instance : NULL;
}
static inline int ocha_valid_input_device(int device) {
    return device >= OCHA_DEV_POINTER && device <= OCHA_DEV_SYSTEM;
}
static inline int ocha_input(ocha_session s, int action, int device, const char *code,
                             const char *label) {
    if (action <= 0 || !ocha_valid_input_device(device) || !code || !*code || !OCHA_HAS_CB(s, bind))
        return OCHA_API_ERROR;
    OchaInputBinding binding = {action, device, code, label ? label : ""};
    return s->bind(s->context, &binding);
}
static inline void ocha_unbind_input(ocha_session s, int action) {
    if (OCHA_HAS_CB(s, unbind))
        s->unbind(s->context, action);
}
static inline int ocha_input_action(ocha_session s, int device, const char *code) {
    if (!ocha_valid_input_device(device) || !code || !*code || !OCHA_HAS_CB(s, input_action))
        return OCHA_ACT_NONE;
    return s->input_action(s->context, device, code);
}
static inline unsigned ocha_bindings(ocha_session s, OchaInputBinding *out, unsigned capacity) {
    return OCHA_HAS_CB(s, bindings) ? s->bindings(s->context, out, out ? capacity : 0) : 0;
}
#undef OCHA_HAS_CB

#endif
