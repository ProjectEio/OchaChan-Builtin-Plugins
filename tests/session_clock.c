#include "ocha.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int frames, alarm, moves, x, released, inputs, draws, stopped, fail_stop;
} State;

static void *create(ocha_session s) {
    (void)s;
    return calloc(1, sizeof(State));
}
static int parse(ocha_session s) {
    (void)s;
    return OCHA_READY;
}
static int frame(ocha_session s, ocha_event e) {
    State *state = ocha_instance(s);
    ++state->draws;
    if (e->dt > 0) ++state->frames;
    if (!state->alarm) ocha_notify(s, OCHA_NOTICE_TIMER, "120");
    return ocha_request_frames(s, !state->stopped);
}
static int timer(ocha_session s, ocha_event e) {
    (void)e;
    State *state = ocha_instance(s);
    ++state->alarm;
    return ocha_notify(s, OCHA_NOTICE_MESSAGE, "alarm");
}
static int input(ocha_session s, ocha_event e) {
    State *state = ocha_instance(s);
    if (e->phase == OCHA_PHASE_MOVE) {
        ++state->moves;
        state->x = (int)e->x;
    } else if (e->code && !strcmp(e->code, "Stats")) {
        char text[160];
        snprintf(text, sizeof(text), "%d %d %d %d %d %d %d", state->frames, state->alarm,
                 state->moves, state->x, state->released, state->inputs, state->draws);
        return ocha_notify(s, OCHA_NOTICE_MESSAGE, text);
    } else if (e->code && !strcmp(e->code, "Idle")) {
        state->stopped = 1;
    } else if (e->code && !strcmp(e->code, "FailStop")) {
        state->fail_stop = 1;
    } else {
        ++state->inputs;
    }
    return 0;
}
static int touch(ocha_session s, ocha_event e) {
    (void)e;
    State *state = ocha_instance(s);
    state->released = state->x;
    return 0;
}
static int stop(ocha_session s, ocha_event e) {
    (void)e;
    State *state = ocha_instance(s);
    if (!state->fail_stop) return 0;
    ocha_set(s, OCHA_FIELD_REASON, "stop failure");
    return OCHA_EVENT_ERROR;
}
static int init(ocha_module_env env, ocha_exports out) {
    if (ocha_on_parse(out, "Clock", parse) || ocha_on_lifecycle(out, create, free) ||
        ocha_on_frame(out, frame) || ocha_on_timer(out, timer) || ocha_on_stop(out, stop) ||
        ocha_on_input(out, input) || ocha_on_touch(out, touch)) return -1;
    return ocha_register_detector(env, ocha_create_detector(".arc", "Clock", ocha_min_size(1)));
}
OCHA_MODULE("clock", OCHA_ENGINE, init)
