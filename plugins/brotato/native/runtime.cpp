// Godot 3 platform backend for Ocha's native session thread. No JVM or Activity.
#include "ocha_abi.h"
#include "core/os/keyboard.h"
#include "drivers/gles2/rasterizer_gles2.h"
#include "drivers/gles3/rasterizer_gles3.h"
#include "drivers/unix/os_unix.h"
#include "main/input_default.h"
#include "main/main.h"
#include "scene/main/scene_tree.h"
#include "servers/audio_server.h"
#include "servers/visual/visual_server_raster.h"
#include "servers/visual/visual_server_wrap_mt.h"
#include <EGL/egl.h>
#include <aaudio/AAudio.h>
#include <android/log.h>
#include <android/native_window.h>
#include <atomic>
#include <sys/system_properties.h>

namespace {
class GameLog : public Logger {
public:
    void logv(const char *format, va_list args, bool error) override {
        __android_log_vprint(error ? ANDROID_LOG_ERROR : ANDROID_LOG_INFO, "Brotato", format, args);
    }
};

// The PC game keeps detached UI nodes and cycles of scripted resources until
// process exit. This ObjectDB belongs to the private Godot 3 runtime. Snapshot
// IDs under its read lock, then release objects while the servers still exist.
void release_game_objects() {
    static Vector<ObjectID> *snapshot;
    Vector<ObjectID> ids;
    snapshot = &ids;
    ObjectDB::debug_objects([](Object *obj) {
        if (obj->get_script_instance() || Object::cast_to<Node>(obj))
            snapshot->push_back(obj->get_instance_id());
    });
    snapshot = nullptr;
    for (int i = 0; i < ids.size(); ++i) {
        Node *node = ObjectDB::get_instance<Node>(ids[i]);
        if (node && !node->get_parent() && !node->is_inside_tree()) memdelete(node);
    }
    for (int i = 0; i < ids.size(); ++i) {
        Reference *ref = ObjectDB::get_instance<Reference>(ids[i]);
        if (ref && ref->get_script_instance()) {
            Ref<Reference> retain(ref);
            ref->set_script_instance(nullptr);
        }
    }
}

// Keep the context alive on a tiny pbuffer while Flutter replaces its surface.
// The EGL display is shared with Flutter, so only destroy our own resources.
struct Display {
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLConfig config = nullptr;
    EGLContext context = EGL_NO_CONTEXT;
    EGLSurface buffer = EGL_NO_SURFACE;
    EGLSurface surface = EGL_NO_SURFACE;

    bool open() {
        display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (!display || !eglInitialize(display, nullptr, nullptr)) return false;
        const EGLint attrs[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
            EGL_SURFACE_TYPE, EGL_WINDOW_BIT | EGL_PBUFFER_BIT,
            EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
            EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8, EGL_NONE};
        EGLint count = 0;
        if (!eglChooseConfig(display, attrs, &config, 1, &count) || !count) return false;
        const EGLint version[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
        context = eglCreateContext(display, config, EGL_NO_CONTEXT, version);
        const EGLint size[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
        buffer = eglCreatePbufferSurface(display, config, size);
        return context && buffer;
    }

    bool attach(void *window) {
        if (!eglMakeCurrent(display, buffer, buffer, context)) return false;
        if (surface) eglDestroySurface(display, surface);
        surface = EGL_NO_SURFACE;
        if (!window) return true;
        surface = eglCreateWindowSurface(display, config, static_cast<ANativeWindow *>(window), nullptr);
        if (!surface || !eglMakeCurrent(display, surface, surface, context)) return false;
        eglSwapInterval(display, 0);
        return true;
    }

    ~Display() {
        if (context && eglGetCurrentContext() == context)
            eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (surface) eglDestroySurface(display, surface);
        if (buffer) eglDestroySurface(display, buffer);
        if (context) eglDestroyContext(display, context);
    }
};

class Sound : public AudioDriver {
    AAudioStream *stream = nullptr;
    Mutex mutex;
    static aaudio_data_callback_result_t mix(AAudioStream *, void *ctx, void *dst, int32_t frames) {
        Sound &audio = *static_cast<Sound *>(ctx);
        auto *out = static_cast<int32_t *>(dst);
        if (audio.mutex.try_lock() == OK) {
            audio.audio_server_process(frames, out);
            audio.mutex.unlock();
        } else {
            memset(out, 0, frames * 2 * sizeof(*out));
        }
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }

public:
    const char *get_name() const override { return "Android"; }
    int get_mix_rate() const override { return 48000; }
    SpeakerMode get_speaker_mode() const override { return SPEAKER_MODE_STEREO; }
    void lock() override { mutex.lock(); }
    void unlock() override { mutex.unlock(); }
    Error init() override {
        AAudioStreamBuilder *builder = nullptr;
        if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK) return ERR_UNAVAILABLE;
        AAudioStreamBuilder_setSampleRate(builder, get_mix_rate());
        AAudioStreamBuilder_setChannelCount(builder, 2);
        AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I32);
        AAudioStreamBuilder_setDataCallback(builder, mix, this);
        const auto result = AAudioStreamBuilder_openStream(builder, &stream);
        AAudioStreamBuilder_delete(builder);
        return result == AAUDIO_OK ? OK : ERR_UNAVAILABLE;
    }
    void start() override { if (stream) AAudioStream_requestStart(stream); }
    void pause() { if (stream) AAudioStream_requestPause(stream); }
    void finish() override {
        if (stream) {
            AAudioStream_requestStop(stream);
            AAudioStream_close(stream);
            stream = nullptr;
        }
    }
    ~Sound() override { finish(); }
};

// Ocha reports pointer coordinates in the same 1280 x 720 space as the texture.
class GameOS : public OS_Unix {
    VideoMode mode;
    String saves;
    String locale;
    VisualServer *video = nullptr;
    int driver = VIDEO_DRIVER_GLES2;
    InputDefault *input = nullptr;
    MainLoop *loop = nullptr;
    Sound sound;
    bool initialized = false;
    bool started = false;
    bool paused = false;
    bool focused = false;
    bool pointer = false, dragging = false;
    Point2 origin, mouse;
    int held = 0;

public:
    Display screen;

    explicit GameOS(const char *root) {
        mode.width = 1280;
        mode.height = 720;
        mode.fullscreen = true;
        mode.resizable = false;
        saves = String::utf8(root).plus_file("brotato");
        char value[PROP_VALUE_MAX] = {};
        if (!__system_property_get("persist.sys.locale", value))
            __system_property_get("ro.product.locale", value);
        locale = value[0] ? String::utf8(value).replace("-", "_") : String("zh_CN");
        Vector<Logger *> logs;
        logs.push_back(memnew(GameLog));
        _set_logger(memnew(CompositeLogger(logs)));
        AudioDriverManager::add_driver(&sound);
    }
    String get_user_data_dir() const override { return saves; }
    String get_data_path() const override { return saves; }
    String get_cache_path() const override { return saves.plus_file("cache"); }
    String get_config_path() const override { return saves.plus_file("config"); }
    String get_executable_path() const override { return OS::get_executable_path(); }
    String get_name() const override { return "Android"; }
    String get_locale() const override { return locale; }
    bool _check_internal_feature_support(const String &feature) override {
        return feature == "mobile" || feature == "arm64-v8a";
    }
    Error execute(const String &, const List<String> &, bool, ProcessID *, String *, int *, bool,
                  Mutex *, bool) override { return ERR_UNAVAILABLE; }
    Error kill(const ProcessID &) override { return ERR_UNAVAILABLE; }
    Error open_dynamic_library(const String, void *&, bool) override { return ERR_UNAVAILABLE; }
    int get_video_driver_count() const override { return 2; }
    const char *get_video_driver_name(int index) const override {
        return index == VIDEO_DRIVER_GLES3 ? "GLES3" : "GLES2";
    }
    int get_current_video_driver() const override { return driver; }
    int get_audio_driver_count() const override { return 1; }
    const char *get_audio_driver_name(int) const override { return "Android"; }
    Point2 get_mouse_position() const override { return mouse; }
    int get_mouse_button_state() const override { return pointer && !dragging ? BUTTON_MASK_LEFT : 0; }
    void set_window_title(const String &) override {}
    void set_video_mode(const VideoMode &, int) override {}
    VideoMode get_video_mode(int) const override { return mode; }
    void get_fullscreen_mode_list(List<VideoMode> *, int) const override {}
    Size2 get_window_size() const override { return Size2(mode.width, mode.height); }
    bool can_draw() const override { return screen.surface != EGL_NO_SURFACE; }
    MainLoop *get_main_loop() const override { return loop; }
    void set_main_loop(MainLoop *next) override {
        loop = next;
        input->set_main_loop(loop);
    }
    void delete_main_loop() override {
        if (loop) memdelete(loop);
        loop = nullptr;
        release_game_objects();
    }
    Error initialize(const VideoMode &, int requested, int audio) override {
        if (requested == VIDEO_DRIVER_GLES3 && RasterizerGLES3::is_viable() == OK) {
            driver = VIDEO_DRIVER_GLES3;
            RasterizerGLES3::register_config();
            RasterizerGLES3::make_current();
        } else {
            if (RasterizerGLES2::is_viable() != OK) return ERR_UNAVAILABLE;
            RasterizerGLES2::register_config();
            RasterizerGLES2::make_current();
        }
        video = memnew(VisualServerRaster);
        if (get_render_thread_mode() != RENDER_THREAD_UNSAFE)
            video = memnew(VisualServerWrapMT(video, false));
        video->init();
        AudioDriverManager::initialize(audio);
        input = memnew(InputDefault);
        input->set_use_input_buffering(true);
        return OK;
    }
    void finalize() override {
        if (video) {
            video->finish();
            memdelete(video);
            video = nullptr;
        }
        if (input) memdelete(input);
        input = nullptr;
    }

    bool start_game(const char *pack, void *window) {
        if (!screen.open() || !screen.attach(window)) return false;
        char flag[] = "--main-pack";
        char *args[] = {flag, const_cast<char *>(pack)};
        if (Main::setup("apk", 2, args) != OK) return false;
        initialized = true;
        if (!Main::start() || !loop) return false;
        loop->init();
        focused = started = true;
        return true;
    }

    ~GameOS() override {
        sound.pause();
        if (started && loop) {
            SceneTree *tree = Object::cast_to<SceneTree>(loop);
            if (tree) tree->quit();
            loop->finish();
        }
        if (initialized) Main::cleanup(true);
    }

    void key(int code, bool down) {
        Ref<InputEventKey> event;
        event.instance();
        event->set_scancode(code);
        event->set_physical_scancode(code);
        event->set_pressed(down);
        input->parse_input_event(event);
    }
    void move(int next) {
        const int keys[] = {KEY_A, KEY_D, KEY_W, KEY_S};
        for (int i = 0; i < 4; ++i) {
            const int bit = 1 << i;
            if ((held ^ next) & bit) key(keys[i], next & bit);
        }
        held = next;
    }
    void motion(Point2 to) {
        Ref<InputEventMouseMotion> event;
        event.instance();
        event->set_position(to);
        event->set_global_position(to);
        event->set_relative(to - mouse);
        event->set_button_mask(get_mouse_button_state());
        mouse = to;
        input->parse_input_event(event);
    }
    void button(bool down) {
        Ref<InputEventMouseButton> event;
        event.instance();
        event->set_position(mouse);
        event->set_global_position(mouse);
        event->set_button_index(BUTTON_LEFT);
        event->set_button_mask(down ? BUTTON_MASK_LEFT : 0);
        event->set_pressed(down);
        input->parse_input_event(event);
    }
    void release() {
        if (pointer && !dragging) button(false);
        pointer = dragging = false;
        move(0);
    }
    void focus() {
        const bool next = can_draw() && !paused;
        if (next == focused) return;
        focused = next;
        if (focused) {
            sound.start();
            loop->notification(MainLoop::NOTIFICATION_APP_RESUMED);
            loop->notification(MainLoop::NOTIFICATION_WM_FOCUS_IN);
            Main::force_redraw();
        } else {
            release();
            sound.pause();
            loop->notification(MainLoop::NOTIFICATION_WM_FOCUS_OUT);
            loop->notification(MainLoop::NOTIFICATION_APP_PAUSED);
        }
    }
    int event(const OchaEvent &e) {
        const Point2 point(e.x, e.y);
        switch (e.type) {
            case OCHA_SURFACE:
                if (!screen.attach(e.window)) return -1;
                focus();
                break;
            case OCHA_PAUSE:
            case OCHA_RESUME:
                paused = e.type == OCHA_PAUSE;
                focus();
                break;
            case OCHA_FRAME:
                if (!focused) break;
                if (Main::iteration()) return 1;
                if (!eglSwapBuffers(screen.display, screen.surface)) return -1;
                break;
            case OCHA_DOWN:
                if (!focused) break;
                release();
                motion(point);
                origin = point;
                pointer = true;
                button(true);
                break;
            case OCHA_TOUCH:
            case OCHA_CANCEL:
                if (pointer && !dragging && e.type == OCHA_TOUCH) motion(point);
                release();
                break;
            case OCHA_INPUT:
                if (!focused) break;
                if (e.device == OCHA_DEV_POINTER && pointer && e.phase == OCHA_PHASE_MOVE) {
                    const Point2 delta = point - origin;
                    const float length = delta.length();
                    if (!dragging && origin.x < 576 && origin.y > 288 && length > 25) {
                        button(false);
                        dragging = true;
                    }
                    if (!dragging) motion(point);
                    else {
                        const float t = length * 0.38f;
                        const int x = delta.x < -t ? 1 : delta.x > t ? 2 : 0;
                        const int y = delta.y < -t ? 4 : delta.y > t ? 8 : 0;
                        move(length > 25 ? x | y : 0);
                    }
                } else if (e.device == OCHA_DEV_KEY && e.code) {
                    const String code(e.code);
                    const int value = code == "KeyA" || code == "ArrowLeft" ? KEY_A :
                        code == "KeyD" || code == "ArrowRight" ? KEY_D :
                        code == "KeyW" || code == "ArrowUp" ? KEY_W :
                        code == "KeyS" || code == "ArrowDown" ? KEY_S :
                        code == "Escape" ? KEY_ESCAPE : code == "Enter" ? KEY_ENTER : 0;
                    if (value) key(value, e.phase == OCHA_PHASE_DOWN);
                }
                break;
            case OCHA_BACK:
                key(KEY_ESCAPE, true);
                key(KEY_ESCAPE, false);
                break;
        }
        return 0;
    }
};

// Godot 3 keeps global singletons. Do not let a second session replace them.
std::atomic_flag busy = ATOMIC_FLAG_INIT;
} // namespace

extern "C" __attribute__((visibility("default")))
int brotato_event_v1(void **instance, const OchaEvent *e, const char *pack, const char *root) {
    auto *game = static_cast<GameOS *>(*instance);
    if (!e || e->type == OCHA_STOP) {
        if (game) {
            delete game;
            *instance = nullptr;
            busy.clear();
            __android_log_print(ANDROID_LOG_INFO, "Brotato", "Session stopped");
        }
        return 0;
    }
    if (!game) {
        if (e->type != OCHA_FRAME || !e->window) return 0;
        if (busy.test_and_set()) return -1;
        game = new GameOS(root);
        if (!game->start_game(pack, e->window)) {
            delete game;
            busy.clear();
            return -1;
        }
        *instance = game;
        __android_log_print(ANDROID_LOG_INFO, "Brotato", "Native session running");
    }
    return game->event(*e);
}
