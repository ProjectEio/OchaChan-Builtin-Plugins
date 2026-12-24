#ifndef OCHA_UI_H
#define OCHA_UI_H
#include "session.h"

static inline OchaControl ocha_button(int id, const char *label) {
    OchaControl c = {OCHA_BUTTON, id, label, 0, 0, 0, 0, NULL, 0};
    return c;
}
static inline OchaControl ocha_toggle(int id, const char *label, int checked) {
    OchaControl c = {OCHA_TOGGLE, id, label, checked, 0, 1, 1, NULL, 0};
    return c;
}
static inline OchaControl ocha_slider(int id, const char *label, int value, int min, int max, int step) {
    OchaControl c = {OCHA_SLIDER, id, label, value, min, max, step, NULL, 0};
    return c;
}
static inline OchaControl ocha_select(int id, const char *label, int selected,
                                      const char *const *options, unsigned count) {
    OchaControl c = {OCHA_SELECT, id, label, selected, 0, count && count <= OCHA_MAX_CONTROLS ? (int)count - 1 : -1, 1, options, count};
    return c;
}

/* Publish the complete current panel. Passing zero items clears it. */
static inline int ocha_ui(ocha_session s, const OchaControl *items, unsigned count) {
    if (!ocha_valid_session(s) || !s->ui || count > OCHA_MAX_CONTROLS || (count && !items))
        return OCHA_API_ERROR;
    return s->ui(s->context, items, count);
}

#ifdef __cplusplus
#include <initializer_list>
inline int ocha_ui(ocha_session s, std::initializer_list<OchaControl> items) {
    return ocha_ui(s, items.begin(), (unsigned)items.size());
}
template <size_t N>
inline OchaControl ocha_select(int id, const char *label, int selected, const char *const (&options)[N]) {
    return ocha_select(id, label, selected, options, N);
}
#endif
#endif
