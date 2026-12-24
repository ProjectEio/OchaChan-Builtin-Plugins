#include "ocha.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned hits;
static const char *filter(const char *text) { return text; }
static int has_cap(void *p, OchaCapability cap) {
    assert(p == &hits);
    return cap == OCHA_CAP_FILE_INDEX ? 1 : 0;
}
static const char *list_files(void *p, const char *name_or_suffix) {
    assert(p == &hits && name_or_suffix);
    if (!*name_or_suffix) return "HD/Scenario/0000\n";
    return !strcmp(name_or_suffix, ".gb") ? "a/game.gb\nb/GAME.GB\n" : "";
}
static const char *get_field(void *p, OchaField field) {
    assert(p == &hits);
    return field == OCHA_FIELD_STAGE ? "play" : NULL;
}
static int set_field(void *p, OchaField field, const char *value) {
    assert(p == &hits && value);
    if (field == OCHA_FIELD_STAGE || (unsigned)field >= (unsigned)OCHA_FIELD_COUNT)
        return OCHA_API_ERROR;
    ++hits;
    return 0;
}
static void emit(void *p, OchaNotice notice, const char *value) {
    assert(p == &hits && (unsigned)notice < (unsigned)OCHA_NOTICE_COUNT && value);
    ++hits;
}
static int bind(void *p, const OchaInputBinding *key) {
    assert(p == &hits && key->action == OCHA_ACT_CONFIRM);
    return strcmp(key->code, "Enter");
}
static int add_detector(void *p, const OchaDetector *d) {
    assert(p == &hits && d->length == 3 && !memcmp(d->prefix, "MAP", 3) && d->source);
    ++hits;
    return 0;
}
static void *create_state(const OchaHost *h) { return (void *)h; }
static void destroy_state(void *p) { (void)p; }
static int parse(ocha_session s) {
    return ocha_set(s, OCHA_FIELD_RUNTIME, "Example");
}
static int event(ocha_session s, ocha_event e) {
    return e->type == OCHA_START ? ocha_notify(s, OCHA_NOTICE_READY, "1") : 0;
}
static int prepare(ocha_session s) {
    return ocha_input(s, OCHA_ACT_CONFIRM, OCHA_DEV_KEY, "Enter", NULL);
}
static int initialize(ocha_module_env env, ocha_exports exports) {
    if (ocha_on_parse(exports, "Example", parse) || ocha_on_start(exports, event) ||
        ocha_on_prepare(exports, prepare)) return -1;
    return ocha_register_detector(env, ocha_create_detector(".map", "Map", ocha_signature("MAP"),
                                                             ocha_source(), ocha_preview()));
}
OCHA_MODULE("example", OCHA_ENGINE, initialize)

int main(void) {
    assert(ocha_valid_path("sub/chapter..1.txt"));
    assert(!ocha_valid_path("/start") && !ocha_valid_path("sub/"));
    assert(!ocha_valid_path("a//b") && !ocha_valid_path("a/./b"));
    assert(!ocha_valid_path("a/../b") && !ocha_valid_path("a\\b"));
    assert(!ocha_valid_path_n("a\0b", 3) && !ocha_valid_path_n("a\tb", 3));
    assert(ocha_valid_path_n("sub/file:tail", 8));
    OchaModuleEnv module = {OCHA_ABI, sizeof(module), &hits, add_detector};
    OchaHost host = {.abi = OCHA_ABI, .size = sizeof(host), .context = &hits,
                     .data_dir = "data", .save_dir = "save",
                     .has_capability = has_cap, .list_files = list_files,
                     .get_field = get_field, .set_field = set_field,
                     .bind = bind, .notify = emit};
    OchaPlugin plugin;
    OchaEvent start = {.type = OCHA_START};
    assert(ocha_module_register(&module, &plugin) == 0 && hits == 1);
    assert(ocha_on_start(&plugin, event) < 0);
    assert(ocha_on_event(&plugin, OCHA_EVENT_COUNT, event) < 0);
    assert(ocha_on_config(&plugin, event) == 0 && plugin.events[OCHA_CONFIG] == event);
    assert(ocha_on_input(&plugin, NULL) < 0);
    assert(ocha_ui(&host, NULL, 1) < 0 && ocha_ui(NULL, NULL, 0) < 0);
    assert(ocha_on_lifecycle(&plugin, NULL, NULL) < 0);
    assert(plugin.parse(&host) == OCHA_READY);
    assert(plugin.prepare(&host) == 0 && plugin.events[OCHA_START](&host, &start) == 0 && hits == 3);
    assert(!strcmp(ocha_data_dir(&host), "data") && !strcmp(ocha_save_dir(&host), "save"));
    assert(!strcmp(ocha_get(&host, OCHA_FIELD_STAGE), "play"));
    assert(!*ocha_get(&host, (OchaField)OCHA_FIELD_COUNT) && !*ocha_get(NULL, OCHA_FIELD_STAGE));
    assert(ocha_set(&host, OCHA_FIELD_STAGE, "x") == OCHA_API_ERROR);
    assert(ocha_set(&host, (OchaField)OCHA_FIELD_COUNT, "x") == OCHA_API_ERROR);
    assert(ocha_has_capability(&host, OCHA_CAP_FILE_INDEX) == 1);
    assert(ocha_has_capability(&host, OCHA_CAP_LOCAL_WEB) == 0);
    assert(ocha_has_capability(&host, (OchaCapability)OCHA_CAP_COUNT) == 0);
    assert(ocha_on_lifecycle(&plugin, create_state, NULL) == OCHA_API_ERROR);
    assert(ocha_on_lifecycle(&plugin, create_state, destroy_state) == 0);
    assert(ocha_on_lifecycle(&plugin, create_state, destroy_state) == OCHA_API_ERROR);
    assert(!ocha_lib_open(&host, "missing") && !ocha_lib_sym(&host, NULL, "symbol"));
    assert(ocha_input_action(&host, OCHA_DEV_KEY, "Enter") == OCHA_ACT_NONE);
    assert(ocha_input(&host, OCHA_ACT_NONE, OCHA_DEV_KEY, "Enter", NULL) == OCHA_API_ERROR);
    assert(ocha_input(&host, OCHA_ACT_CONFIRM, 0, "Enter", NULL) == OCHA_API_ERROR);
    assert(ocha_input(&host, OCHA_ACT_CONFIRM, OCHA_DEV_SYSTEM + 1, "Enter", NULL) == OCHA_API_ERROR);
    assert(ocha_input(&host, OCHA_ACT_CONFIRM, OCHA_DEV_KEY, "", NULL) == OCHA_API_ERROR);
    assert(ocha_bindings(NULL, NULL, 0) == 0);
    assert(!strcmp(ocha_list_files(&host, ""), "HD/Scenario/0000\n"));
    const char *files = ocha_list_files(&host, ".gb");
    char path[32];
    assert(ocha_next_path(&files, path, sizeof(path)) == 1 && !strcmp(path, "a/game.gb"));
    assert(ocha_next_path(&files, path, sizeof(path)) == 1 && !strcmp(path, "b/GAME.GB"));
    assert(ocha_next_path(&files, path, sizeof(path)) == 0 && !*path);
    files = ocha_list_files(&host, ".gb");
    assert(ocha_next_path(&files, path, 4) == -1);
    assert(ocha_next_path(&files, path, sizeof(path)) == 1 && !strcmp(path, "b/GAME.GB"));
    assert(!ocha_list_files(NULL, ".gb") && !ocha_list_files(&host, NULL));
    assert(!ocha_list_files(&host, "../secret") && !ocha_list_files(&host, "."));
    assert(ocha_set_entry(NULL, "game", "name", "format", NULL) < 0);
    assert(ocha_set_entry(&host, "", "name", "format", NULL) < 0);
    assert(ocha_set_entry(&host, "game", "name", "format", "meta") == 0);
    assert(ocha_request_frames(NULL, 1) < 0);
    assert(ocha_index_only(NULL, "reason") < 0);
    OchaPlugin extension = {.abi = OCHA_ABI, .size = sizeof(extension), .kind = OCHA_EXTENSION};
    assert(ocha_on_text(&plugin, filter) < 0);
    assert(ocha_on_text(&extension, NULL) < 0);
    assert(ocha_on_text(&extension, filter) == 0);
    assert(ocha_on_text(&extension, filter) < 0);
    assert(ocha_on_start(&extension, event) == 0);
    assert(extension.events[OCHA_START] == event && !extension.events[OCHA_FRAME]);
    OchaDetector bad = ocha_create_detector("../map", "invalid", ocha_preview());
    assert(ocha_register_detector(&module, bad) < 0 && hits == 7);
    bad.path = ".map";
    bad.preview = ".map";
    bad.prefix = "X";
    bad.length = OCHA_MAX_PREFIX + 1;
    assert(!ocha_valid_detector(&bad) && !ocha_valid_detector(NULL));
    bad.length = 1;
    bad.prefix = NULL;
    assert(!ocha_valid_detector(&bad));
    bad.length = 0;
    assert(ocha_valid_detector(&bad));
    bad = ocha_create_detector(".map", "invalid", ocha_min_size(1), ocha_min_size(2));
    assert(!ocha_valid_detector(&bad));
    bad = ocha_create_detector(".map", "invalid", ocha_contains(NULL));
    assert(!ocha_valid_detector(&bad));
    bad = ocha_create_detector(".map", "invalid", ocha_tail(0));
    assert(!ocha_valid_detector(&bad));
    host.size--;
    assert(!*ocha_data_dir(&host));
    assert(plugin.parse(&host) < 0 && plugin.prepare(&host) < 0 && plugin.events[OCHA_START](&host, &start) < 0);
    host.size = sizeof(host) + 1;
    assert(plugin.parse(&host) == OCHA_READY);
    host.size = offsetof(OchaHost, bindings);
    assert(plugin.parse(&host) < 0);
    host.size = sizeof(host);
    host.abi = 0;
    assert(plugin.parse(&host) < 0);

    assert(ocha_module_register(NULL, &plugin) < 0);
    assert(ocha_module_register(&module, NULL) < 0);
    assert(ocha_on_parse(NULL, "Example", parse) < 0);
    assert(ocha_on_prepare(NULL, prepare) < 0);
    assert(ocha_register_detector(NULL, bad) < 0);
    plugin.size = offsetof(OchaPlugin, text);
    assert(ocha_on_input(&plugin, event) < 0);
    plugin.size = sizeof(plugin) + 1;
    assert(ocha_on_prepare(&plugin, prepare) < 0);
    module.size--;
    assert(ocha_module_register(&module, &plugin) < 0);
    module.size = sizeof(module) + 1;
    assert(ocha_module_register(&module, &plugin) == 0);
    module.size = sizeof(module);
    module.abi = 0;
    assert(ocha_module_register(&module, &plugin) < 0);
    module.abi = OCHA_ABI;
    module.add_detector = NULL;
    assert(ocha_module_register(&module, &plugin) < 0 && hits == 9);
    host.abi = OCHA_ABI;
    assert(!strcmp(ocha_notice_name(OCHA_NOTICE_OPEN_PLAYER), "open_player"));
    assert(!ocha_notice_name(OCHA_NOTICE_COUNT));
    assert(ocha_open_player(&host, NULL) == OCHA_API_ERROR);
    assert(ocha_open_player(&host, "../outside") == OCHA_API_ERROR);
    assert(ocha_open_player(&host, "folder/entry") == 0 && hits == 10);
    assert(!strcmp(ocha_field_name(OCHA_FIELD_COVER), "cover"));
    assert(ocha_set(&host, OCHA_FIELD_COVER, "images/art.png") == 0 && hits == 11);
    puts("SDK C11 registration, metadata, input and ABI validation passed");
}
