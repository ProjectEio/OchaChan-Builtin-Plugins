#include "ocha.h"
#include <string.h>
#include <stdlib.h>

typedef struct { int started, enabled, volume, choice, paused; } State;

static void *create(ocha_session s) {
    return ocha_instance(s) ? NULL : calloc(1, sizeof(State));
}
static int panel(ocha_session s) {
    State *state = ocha_instance(s);
    const char *options[] = {"slow", "fast"};
    OchaControl controls[] = {
        ocha_button(state->enabled ? 101 : 100, state->paused ? "Paused" : "Play"),
        ocha_toggle(102, "Enabled", state->enabled),
        ocha_slider(103, "Volume", state->volume, 0, 10, 2),
        ocha_select(104, "Speed", state->choice, options, 2),
    };
    if (ocha_ui(s, controls, 4)) return -1;
    controls[2].id = 102;
    return ocha_ui(s, controls, 4) == OCHA_API_ERROR ? 0 : -1;
}

static int parse(ocha_session s) {
    const char *title = ocha_get(s, OCHA_FIELD_TITLE);
    if (!strcmp(title, "stop") || !strcmp(title, "negative-parse"))
        return -1; /* must never be reached after a runnable engine */
    ocha_set(s, OCHA_FIELD_BINARY, "pipeline.exe");
    if (ocha_set(s, OCHA_FIELD_COVER, "../outside.png") != OCHA_API_ERROR ||
        ocha_set(s, OCHA_FIELD_COVER, "images/pipeline.png"))
        return OCHA_API_ERROR;
    if (!strcmp(title, "pass")) return OCHA_DECLINED;
    if (!strcmp(title, "bad-parse")) return 99;
    return !strcmp(title, "index") ? OCHA_INDEX_ONLY : OCHA_READY;
}
static int prepare(ocha_session s) {
    return ocha_set(s, OCHA_FIELD_TOOLS, "prepared");
}
static int surface(ocha_session s, ocha_event e) {
    return e->window == ocha_window(s) && e->width == ocha_view_width(s) &&
           e->height == ocha_view_height(s) && e->width > 0 && e->height > 0 ? 0 : -1;
}
static int start(ocha_session s, ocha_event e) {
    State *state = ocha_instance(s);
    if (e->type != OCHA_START || surface(s, e) || state->started++) return -1;
    if (ocha_input(s, 105, OCHA_DEV_POINTER, "MouseRight", "Menu")) return -1;
    return panel(s);
}
static int frame(ocha_session s, ocha_event e) {
    State *state = ocha_instance(s);
    if (!state->started || surface(s, e)) return -1;
    if (state->volume) {
        float x = state->volume == 8 ? e->dt * 1000 : 32;
        ocha_draw_text(s, 1, x, 18, 24, 500, 0xfe123456u, "Pipeline / 测试");
    }
    if (state->choice) ocha_set_font(s, "fixture.font", 0x100000001ULL, 1024);
    else ocha_set_font(s, "", 0, 0);
    return ocha_request_frames(s, 1);
}
static int pause_game(ocha_session s, ocha_event e) {
    State *state = ocha_instance(s);
    state->paused = e->type == OCHA_PAUSE;
    return panel(s);
}
static int input(ocha_session s, ocha_event e) {
    State *state = ocha_instance(s);
    if (e->phase == OCHA_PHASE_CANCEL) return ocha_notify(s, OCHA_NOTICE_MESSAGE, "released");
    if (e->phase == OCHA_PHASE_UP) state->enabled = !state->enabled;
    return panel(s);
}
static int config(ocha_session s, ocha_event e) {
    State *state = ocha_instance(s);
    if (e->action == 102) state->enabled = e->value;
    if (e->action == 103) state->volume = e->value;
    if (e->action == 104) state->choice = e->value;
    return panel(s);
}
static int initialize(ocha_module_env env, ocha_exports exports) {
    if (ocha_on_parse(exports, "Pipeline", parse) || ocha_on_lifecycle(exports, create, free) ||
        ocha_on_start(exports, start) || ocha_on_surface(exports, surface) ||
        ocha_on_frame(exports, frame) ||
        ocha_on_pause(exports, pause_game) || ocha_on_resume(exports, pause_game) ||
        ocha_on_input(exports, input) || ocha_on_config(exports, config) ||
        ocha_on_prepare(exports, prepare)) return -1;
    return ocha_register_detector(env, ocha_create_detector(".arc", "Pipeline", ocha_min_size(1)));
}
OCHA_MODULE("pipeline", OCHA_ENGINE, initialize)
