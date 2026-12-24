/* An engine unknown to the host exercises the complete player hand-off. */
#include <ocha.h>

static int parse(ocha_session s) {
    ocha_open_player(s, "too-early");
    return OCHA_READY;
}

static int start(ocha_session s, ocha_event e) {
    (void)e;
    if (ocha_open_player(s, "../outside") != OCHA_API_ERROR) return OCHA_EVENT_ERROR;
    return ocha_open_player(s, ocha_get(s, OCHA_FIELD_ENTRY));
}

#ifndef OCHA_TEST_START_ONLY
static int frame(ocha_session s, ocha_event e) {
    (void)e;
    return ocha_open_player(s, "too-late");
}
#endif

static int initialize(ocha_module_env env, ocha_exports out) {
    if (ocha_on_parse(out, "Test", parse) || ocha_on_start(out, start))
        return OCHA_API_ERROR;
#ifndef OCHA_TEST_START_ONLY
    if (ocha_on_frame(out, frame)) return OCHA_API_ERROR;
#endif
    return ocha_register_detector(env, ocha_create_detector(".probe", "Probe", ocha_min_size(1)));
}

OCHA_MODULE("test_player", OCHA_ENGINE, initialize)
