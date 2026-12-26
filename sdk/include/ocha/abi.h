#ifndef OCHA_ABI_H
#define OCHA_ABI_H

#include <stddef.h>

/* ABI 8. Strings are UTF-8. Keep struct layouts append-only. */
#define OCHA_ABI 8
#define OCHA_ENGINE 1
#define OCHA_EXTENSION 3
#define OCHA_MAX_FORMATS 128u
#define OCHA_MAX_PREFIX 64u
#define OCHA_MAX_FILENAME 255u
/* Logical canvas size for normalized pointer/input coordinates and text overlays.
   Surface, start and frame events carry physical view dimensions instead. */
#define OCHA_LOGICAL_WIDTH 1280
#define OCHA_LOGICAL_HEIGHT 720

/* API helper error (distinct from OchaParseResult values). */
#define OCHA_API_ERROR (-1)

/* Lifecycle, surface & input event types */
#define OCHA_START 1
#define OCHA_FRAME 2
#define OCHA_TOUCH 3
#define OCHA_PAUSE 4
#define OCHA_RESUME 5
#define OCHA_STOP 6
#define OCHA_DOWN 7
#define OCHA_CANCEL 8
#define OCHA_TIMER 9
#define OCHA_BACK 10
#define OCHA_INPUT 11
#define OCHA_SURFACE 12
#define OCHA_CONFIG 13
#define OCHA_EVENT_COUNT 14

/* Unbound events carry NONE. Plugins explicitly assign positive action IDs. */
#define OCHA_ACT_NONE 0
#define OCHA_ACT_CONFIRM 1
#define OCHA_ACT_BACK 2
/* Suggested start for module-local actions, not a validation threshold. */
#define OCHA_ACT_USER 100

/* Input device & phase constants */
#define OCHA_DEV_POINTER 1
#define OCHA_DEV_KEY 2
#define OCHA_DEV_GAMEPAD 3
#define OCHA_DEV_SYSTEM 4

#define OCHA_PHASE_DOWN 1
#define OCHA_PHASE_UP 2
#define OCHA_PHASE_CANCEL 3
#define OCHA_PHASE_MOVE 4

/* Typed container metadata fields (replaces magic strings). */
typedef enum OchaField {
    OCHA_FIELD_ENTRY = 0,
    OCHA_FIELD_BINARY = 1,
    OCHA_FIELD_METADATA = 2,
    OCHA_FIELD_RUNTIME = 3,
    OCHA_FIELD_FORMAT = 4,
    OCHA_FIELD_VERSION = 5,
    OCHA_FIELD_TITLE = 6,
    OCHA_FIELD_TOOLS = 7,
    OCHA_FIELD_REASON = 8,
    OCHA_FIELD_STAGE = 9, /* read-only */
    OCHA_FIELD_COVER = 10, /* optional image path relative to the game data directory */
    OCHA_FIELD_COUNT
} OchaField;

/* Typed host capabilities (replaces magic capability strings). */
typedef enum OchaCapability {
    OCHA_CAP_LOCAL_WEB = 0,
    OCHA_CAP_FILE_INDEX = 1,
    OCHA_CAP_COUNT
} OchaCapability;

/* Typed host notification kinds (replaces magic notification strings). */
typedef enum OchaNotice {
    OCHA_NOTICE_MESSAGE = 0,
    OCHA_NOTICE_TIMER = 1,
    OCHA_NOTICE_MODAL = 2,
    OCHA_NOTICE_FULLSCREEN = 3,
    OCHA_NOTICE_ANIMATING = 4,
    OCHA_NOTICE_OPEN_WEB = 5,
    OCHA_NOTICE_READY = 6,
    /* Relative entry only. The host supplies the registered engine ID. */
    OCHA_NOTICE_OPEN_PLAYER = 7,
    /* Optional presentation requests. Logical pointer coordinates are unchanged. */
    OCHA_NOTICE_SURFACE_SIZE = 8,
    OCHA_NOTICE_CLOSE_GAME = 9,
    OCHA_NOTICE_HAPTIC = 10,
    OCHA_NOTICE_COUNT
} OchaNotice;

/* Event callback return codes. */
enum OchaEventResult { OCHA_EVENT_OK = 0, OCHA_EVENT_ERROR = -1 };

/* Detection belongs to the host. Only matched engines parse assets. */
enum OchaParseResult { OCHA_READY = 0, OCHA_INDEX_ONLY = 1, OCHA_DECLINED = 2 };

typedef struct OchaInputBinding {
    int action;        /* Positive action ID in the current module. */
    int device;        /* OCHA_DEV_* */
    const char *code;  /* e.g. "Enter", "Space", "Escape", "GamepadA" */
    const char *label; /* Optional UTF-8 display label */
} OchaInputBinding;

enum OchaUiKind { OCHA_BUTTON = 1, OCHA_TOGGLE, OCHA_SLIDER, OCHA_SELECT };
#define OCHA_MAX_CONTROLS 128u

/* Scope & placement hints for init-time registered plugin config controls. */
#define OCHA_UI_SCOPE_GLOBAL    1u
#define OCHA_UI_SCOPE_CONTAINER 2u

#define OCHA_UI_SLOT_ENGINE   0
#define OCHA_UI_SLOT_BASIC    1
#define OCHA_UI_SLOT_DISPLAY  2
#define OCHA_UI_SLOT_CONTROLS 3

/* Borrowed only during ocha_ui. IDs are stable within a plugin. */
typedef struct OchaControl {
    int kind, id;
    const char *label;
    int value, min, max, step;
    const char *const *options;
    unsigned count;
} OchaControl;

typedef struct OchaHost {
    unsigned abi, size;
    void *context;

    /* Direct directory paths (UTF-8). Plugins read/write their own files directly. */
    const char *data_dir;   /* Game files directory (<container>/data) */
    const char *save_dir;   /* Container directory (<container>) */
    const char *plugin_dir; /* Loaded plugin directory (may be empty for bare .so) */
    const char *lib_dir;    /* Built-in runtime libraries directory */

    /* Native GPU window handle (ANativeWindow* on Android, HWND on Windows, NULL if detached). */
    void *window;
    unsigned view_width;
    unsigned view_height;

    /* Built-in runtime library lookup & platform dynamic linker API. */
    const char *(*lib_path)(void *, const char *name);
    void *(*lib_open)(void *, const char *name_or_path);
    void *(*lib_sym)(void *, void *handle, const char *symbol);
    void (*lib_close)(void *, void *handle);

    /* Typed capability query & import-time file index lookup.
       list_files returns a borrowed newline-separated path list valid until the
       current stage returns (NULL if unsupported, "" if no matches). */
    int (*has_capability)(void *, OchaCapability capability);
    const char *(*list_files)(void *, const char *name_or_suffix);

    /* Typed container metadata access.
       get_field returns a borrowed UTF-8 pointer valid until the next set_field
       call or return of the current callback. set_field returns 0 on success
       and -1 if the field is invalid or read-only. */
    const char *(*get_field)(void *, OchaField field);
    int (*set_field)(void *, OchaField field, const char *value);

    /* Typed host notification callback. */
    void (*notify)(void *, OchaNotice notice, const char *value);

    /* Lightweight UTF-8 text overlay coords (0 pixel copies). */
    void (*set_font)(void *, const char *abs_file, unsigned long long offset, unsigned length);
    void (*draw_text)(void *, int centered, float x, float y, float size, float max_w,
                      unsigned argb, const char *utf8);

    /* Native SDK input binding API */
    int (*bind)(void *, const OchaInputBinding *binding);
    void (*unbind)(void *, int action);
    int (*input_action)(void *, int device, const char *code);
    unsigned (*bindings)(void *, OchaInputBinding *out, unsigned capacity);

    /* Private to this module in this session. Never shared across games. */
    void *instance;
    int (*ui)(void *, const OchaControl *, unsigned count);
} OchaHost;

typedef struct OchaEvent {
    int type;         /* OCHA_START .. OCHA_CONFIG */
    int action;       /* Resolved action ID (0 if raw pointer/unbound) */
    int phase;        /* OCHA_PHASE_* */
    float dt, x, y;   /* Logical canvas coords [0..OCHA_LOGICAL_WIDTH/HEIGHT] for input events */
    float width, height; /* Physical view size on START/SURFACE/FRAME; logical size on input events */
    void *window;     /* Valid on OCHA_SURFACE (NULL when surface is destroyed) */
    const char *code; /* Optional raw input code (UTF-8) */
    int value;        /* OCHA_CONFIG value; action is the control ID */
    int device;       /* OCHA_DEV_* for input */
} OchaEvent;

typedef int (*ocha_event_fn)(const OchaHost *, const OchaEvent *);

typedef struct OchaPlugin {
    unsigned abi, size, kind;
    const char *id;
    const char *runtime;
    int (*parse)(const OchaHost *);
    int (*prepare)(const OchaHost *); /* first import only */
    ocha_event_fn events[OCHA_EVENT_COUNT];
    const char *(*text)(const char *);
    /* Optional instance lifecycle hooks (NULL allowed for stateless plugins). */
    void *(*create)(const OchaHost *);
    void (*destroy)(void *);
} OchaPlugin;

/* Plain data only. A leading dot matches a suffix, other paths start at a
   directory boundary. The host copies all strings during registration. */
/* OCHA_HTML_PARSE asks the module's normal parser to verify a matched page
   before launch. No executable code is accepted in a detector. */
enum OchaPageKind { OCHA_NATIVE, OCHA_HTML, OCHA_HTML_PARSE };
typedef struct OchaDetector {
    const char *path, *tag, *prefix, *contains, *companion, *preview;
    unsigned length, minimum, tail, source;
    unsigned page;
    const char *second, *asset;
} OchaDetector;

typedef struct OchaModuleEnv {
    unsigned abi, size;
    void *context;
    int (*add_detector)(void *, const OchaDetector *);
    int (*add_config)(void *, unsigned scope, int slot, const OchaControl *item);
} OchaModuleEnv;

typedef int (*OchaModuleInit)(const OchaModuleEnv *, OchaPlugin *);

/* Registration and session handles have distinct lifetimes. */
typedef const OchaModuleEnv *ocha_module_env;
typedef OchaPlugin *ocha_exports;
typedef const OchaHost *ocha_session;
typedef const OchaEvent *ocha_event;
typedef int (*ocha_stage_fn)(ocha_session);

#endif
