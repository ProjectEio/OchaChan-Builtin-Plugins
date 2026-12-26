#pragma once
#include "formats.hpp"
#include "ocha_util.h"
#include "runtime/native_output.hpp"
#include "runtime/inputs.hpp"
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <string>

namespace ocha::retro {

// ABI v1 subset. The controller handoff and all core callbacks are synchronous
// on the engine thread. A core has no context parameter in its callback ABI.
struct Info { const char *name, *version, *extensions; bool fullPath, blockExtract; };
struct Game { const char *path; const void *data; size_t size; const char *meta; };
struct Geometry { unsigned w, h, maxW, maxH; float aspect; };
struct AvInfo { Geometry geometry; double fps, rate; };
struct Timing { void (*tick)(int64_t); int64_t interval; };
struct Audio { void (*pull)(); void (*enable)(bool); };
struct Perf {
    int64_t (*micros)();
    uint64_t (*features)(), (*counter)();
    void (*add)(void *), (*start)(void *), (*stop)(void *), (*log)();
};
struct Variable { const char *key, *value; };
struct Log { void (*write)(int, const char *, ...); };

struct Core {
    runtime::Builtin lib;
    unsigned (*api_version)();
    void (*set_environment)(bool (*)(unsigned, void *));
    void (*set_video_refresh)(void (*)(const void *, unsigned, unsigned, size_t));
    void (*set_audio_sample)(void (*)(int16_t, int16_t));
    void (*set_audio_sample_batch)(size_t (*)(const int16_t *, size_t));
    void (*set_input_poll)(void (*)());
    void (*set_input_state)(int16_t (*)(unsigned, unsigned, unsigned, unsigned));
    void (*init)(), (*deinit)(), (*run)(), (*unload_game)();
    void (*get_system_info)(Info *);
    void (*get_system_av_info)(AvInfo *);
    bool (*load_game)(const Game *);
    void *(*get_memory_data)(unsigned);
    size_t (*get_memory_size)(unsigned), (*serialize_size)();
    bool (*serialize)(void *, size_t), (*unserialize)(const void *, size_t);
    bool open(ocha_session env, const char *name) {
        if (!lib.open(env, name)) return false;
#define LINK(f) lib.bind(f, "retro_" #f)
        return LINK(api_version) && api_version() == 1 && LINK(set_environment) &&
               LINK(set_video_refresh) && LINK(set_audio_sample) && LINK(set_audio_sample_batch) &&
               LINK(set_input_poll) && LINK(set_input_state) && LINK(init) && LINK(deinit) &&
               LINK(run) && LINK(unload_game) && LINK(get_system_info) && LINK(get_system_av_info) &&
               LINK(load_game) && LINK(get_memory_data) && LINK(get_memory_size) &&
               LINK(serialize_size) && LINK(serialize) && LINK(unserialize);
#undef LINK
    }
};

inline bool read(ocha_session env, const char *rel, std::vector<uint8_t> &data, size_t limit,
                 bool prefixOnly = false) {
    char path[4096];
    if (!rel || !*rel || !runtime::joinPath(path, sizeof(path), ocha_data_dir(env), rel)) return false;
    FILE *f = runtime::openBinary(path, "rb");
    if (!f) return false;
    auto size = runtime::seekOffset(f, 0, SEEK_END) ? runtime::tellOffset(f) : 0;
    if (prefixOnly && size > limit) size = limit;
    bool ok = size && size <= limit && runtime::seekOffset(f, 0, SEEK_SET);
    if (ok) {
        data.resize(size);
        ok = fread(data.data(), 1, size, f) == size;
    }
    fclose(f);
    return ok;
}

struct Player {
    bool (*files)(void *) = nullptr;
    Core core{};
    runtime::Output out;
    Timing timing{};
    Audio audio{};
    AvInfo av{};
    const char *const library;
    std::string path, saveDir, root, saveKey;
    std::vector<uint8_t> bytes;
    std::vector<int16_t> samples;
    unsigned format = 0, held = 0, pulse = 0, touch = 0;
    enum class Phase { Idle, Initialized, Loaded };
    Phase phase = Phase::Idle;
    bool paused = false, ended = false;
    double elapsed = 0, gameTime = 0;
    // libretro callbacks have no user data. Only one session may claim this core.
    static inline std::atomic<Player *> owner{nullptr};
    static Player *current() { return owner.load(std::memory_order_relaxed); }
    explicit Player(const char *library) : library(library) {}
    ~Player() { close(); }

    int accept(ocha_session env, const char *title, const char *kind) {
        const char *entry = ocha_get(env, OCHA_FIELD_ENTRY);
        char full[4096];
        if (!runtime::joinPath(full, sizeof(full), ocha_data_dir(env), entry)) return OCHA_DECLINED;
        if (!ocha_lib_path(env, library)) return ocha_index_only(env, "缺少原生运行库");
        path = full;
        root = ocha_data_dir(env);
        saveDir = ocha_save_dir(env);
        std::string rel = entry;
        unsigned hash = 2166136261u;
        for (unsigned char c : rel) hash = (hash ^ c) * 16777619u;
        saveKey = std::string(spec.id) + "-" + std::to_string(hash);
        return ocha_set_entry(env, rel.c_str(), title, kind, rel.c_str());
    }
    static void log(int level, const char *fmt, ...) {
        if (level < 2 || !fmt) return;
        va_list args;
        va_start(args, fmt);
        vfprintf(stderr, fmt, args);
        va_end(args);
    }
    static int64_t micros() {
        // Game timers advance with the emulated clock, including after pause.
        return int64_t(current()->gameTime * 1000000.0);
    }
    static bool environment(unsigned cmd, void *arg) {
        auto &p = *current();
        cmd &= 0xffff;
        if (cmd == 7) { p.ended = true; return true; }
        if (cmd == 51) return true; // joypad bitmasks
        if (!arg) return false;
        switch (cmd) {
        case 3: *static_cast<bool *>(arg) = true; return true;
        case 9: case 31: *static_cast<const char **>(arg) = p.saveDir.c_str(); return !p.saveDir.empty();
        case 30: *static_cast<const char **>(arg) = p.root.c_str(); return true;
        case 10:
            if (*static_cast<unsigned *>(arg) > 2) return false;
            p.format = *static_cast<unsigned *>(arg);
            return true;
        case 11: case 16: case 18: return true;
        case 15: {
            auto &v = *static_cast<Variable *>(arg);
            v.value = ocha_equal(v.key, "easyrpg_debug_mode") ? "Disabled" : nullptr;
            return v.value != nullptr;
        }
        case 17: *static_cast<bool *>(arg) = false; return true;
        case 21: p.timing = *static_cast<Timing *>(arg); return true;
        case 22: p.audio = *static_cast<Audio *>(arg); return true;
        case 27:
            static_cast<Log *>(arg)->write = log;
            return true;
        case 28:
            *static_cast<Perf *>(arg) = {micros, []() -> uint64_t { return 0; },
                []() -> uint64_t { return micros(); }, [](void *){}, [](void *){}, [](void *){}, []{}};
            return true;
        case 32: p.av = *static_cast<AvInfo *>(arg); return true;
        case 37: p.av.geometry = *static_cast<Geometry *>(arg); return true;
        case 39: case 52: *static_cast<unsigned *>(arg) = 0; return true;
        case 45: return p.files && p.files(arg);
        case 47: *static_cast<int *>(arg) = 3; return true;
        case 49: *static_cast<float *>(arg) = 60; return true;
        default: return false;
        }
    }
    static void video(const void *data, unsigned w, unsigned h, size_t pitch) {
        auto &p = *current();
        if (!data || data == reinterpret_cast<void *>(-1) ||
            pitch < w * (p.format == 1 ? 4u : 2u) || !p.out.resize(w, h)) return;
        auto *dst = p.out.pixels.data();
        for (unsigned y = 0; y < h; ++y) {
            auto *row = static_cast<const uint8_t *>(data) + y * pitch;
            for (unsigned x = 0; x < w; ++x) {
                uint32_t r, g, b;
                if (p.format == 1) {
                    uint32_t v;
                    memcpy(&v, row + x * 4, 4);
                    r = (v >> 16) & 255;
                    g = (v >> 8) & 255;
                    b = v & 255;
                } else {
                    uint16_t v;
                    memcpy(&v, row + x * 2, 2);
                    r = ((v >> (p.format == 2 ? 11 : 10)) & 31) * 255 / 31;
                    g = p.format == 2 ? ((v >> 5) & 63) * 255 / 63 : ((v >> 5) & 31) * 255 / 31;
                    b = (v & 31) * 255 / 31;
                }
                *dst++ = 0xff000000u | r | (g << 8) | (b << 16);
            }
        }
    }
    static int16_t input(unsigned port, unsigned device, unsigned, unsigned id) {
        auto &p = *current();
        if (port || device != 1) return 0;
        unsigned bits = p.held | p.pulse | p.touch;
        if (id == 256) return static_cast<int16_t>(bits);
        return id < 16 && (bits & (1u << id));
    }
    void persist(bool restore) {
        if (phase != Phase::Loaded || saveDir.empty()) return;
        size_t size = core.get_memory_size(0);
        if (!size || size > 16u << 20) return;
        auto data = core.get_memory_data(0);
        if (!data) return;
        if (restore) runtime::loadSaveFile(saveDir.c_str(), saveKey.c_str(), data, unsigned(size));
        else runtime::writeSaveFile(saveDir.c_str(), saveKey.c_str(), data, unsigned(size));
    }
    bool snapshot(bool restore) {
        size_t n = core.serialize_size();
        if (!n || n > 64u << 20 || saveDir.empty()) return false;
        std::vector<uint8_t> state(n);
        std::string key = saveKey + "-quick";
        if (restore) return runtime::loadSaveFile(saveDir.c_str(), key.c_str(), state.data(), unsigned(n))
                            && core.unserialize(state.data(), n);
        return core.serialize(state.data(), n)
            && runtime::writeSaveFile(saveDir.c_str(), key.c_str(), state.data(), unsigned(n));
    }
    void close() {
        if (current() != this) return;
        out.detach();
        if (phase == Phase::Loaded) {
            persist(false);
            if (audio.enable) audio.enable(false);
            core.unload_game();
        }
        if (phase != Phase::Idle) core.deinit();
        phase = Phase::Idle;
        core.lib.close();
        owner.store(nullptr, std::memory_order_release);
    }
    bool start(ocha_session env) {
        Player *empty = nullptr;
        if (!owner.compare_exchange_strong(empty, this, std::memory_order_acquire)) return false;
        if (!core.open(env, library)) return false;
        core.set_environment(environment);
        core.set_video_refresh(video);
        core.set_audio_sample([](int16_t l, int16_t r) {
            auto &pcm = current()->samples;
            if (pcm.size() < 384000) { pcm.push_back(l); pcm.push_back(r); }
        });
        core.set_audio_sample_batch([](const int16_t *src, size_t n) {
            current()->out.audio(src, n);
            return n;
        });
        core.set_input_poll([]{});
        core.set_input_state(input);
        core.init();
        phase = Phase::Initialized;
        Info info{};
        core.get_system_info(&info);
        Game game{path.c_str(), nullptr, 0, nullptr};
        if (!info.fullPath) {
            if (bytes.empty()) return false;
            game.size = bytes.size();
            bytes.push_back(0); // Retro8 reads text cartridges as C strings.
            game.data = bytes.data();
        }
        if (!core.load_game(&game)) return false;
        phase = Phase::Loaded;
        core.get_system_av_info(&av);
        if (!(av.fps >= 1 && av.fps <= 240)) av.fps = 60;
        if (av.rate >= 8000 && av.rate <= 192000) out.sampleRate = int(av.rate);
        persist(true);
        if (!out.attach(env, ocha_window(env), false)) return false;
        if (audio.enable) audio.enable(true);
        return !ended;
    }
    void step() {
        gameTime += 1.0 / av.fps;
        if (timing.tick) timing.tick(int64_t(1000000 / av.fps + 0.5));
        core.run();
        if (!ended && audio.pull) audio.pull();
        if (!samples.empty()) {
            out.audio(samples.data(), samples.size() / 2);
            samples.clear();
        }
        pulse = 0;
    }
    static unsigned button(ocha_event e) {
        if (e->action >= OCHA_ACT_UP && e->action <= OCHA_ACT_RIGHT)
            return 1u << (4 + e->action - OCHA_ACT_UP);
        switch (e->action) {
        case OCHA_ACT_BACK: return 1;
        case OCHA_ACT_USER: return 1u << 9;
        case OCHA_ACT_USER + 1: return 2;
        case OCHA_ACT_USER + 2: return 4;
        case OCHA_ACT_MENU: return 8;
        case OCHA_ACT_CONFIRM: return 1u << 8;
        }
        return 0;
    }
    static unsigned pad(float x, float y) {
        if (x >= 640) return y < 150 ? 8 : y > 600 ? 4 : x < 960 ? 1 : 256;
        if (fabsf(x - 320) > fabsf(y - 360)) return x < 320 ? 64 : 128;
        return y < 360 ? 16 : 32;
    }
    int onStart(ocha_session env, ocha_event) {
        if (!start(env)) { close(); return -1; }
        runtime::navigationInputs(env);
        ocha_input(env, OCHA_ACT_CONFIRM, OCHA_DEV_KEY, "KeyZ", "A");
        ocha_input(env, OCHA_ACT_BACK, OCHA_DEV_KEY, "KeyX", "B");
        ocha_input(env, OCHA_ACT_USER, OCHA_DEV_KEY, "KeyC", "X");
        ocha_input(env, OCHA_ACT_USER + 1, OCHA_DEV_KEY, "KeyV", "Y");
        ocha_input(env, OCHA_ACT_USER + 2, OCHA_DEV_KEY, "ShiftLeft", "Select");
        ocha_input(env, OCHA_ACT_MENU, OCHA_DEV_KEY, "Space", "Start");
        ocha_input(env, OCHA_ACT_USER, OCHA_DEV_GAMEPAD, "GamepadX", "X");
        ocha_input(env, OCHA_ACT_USER + 1, OCHA_DEV_GAMEPAD, "GamepadY", "Y");
        ocha_input(env, OCHA_ACT_USER + 2, OCHA_DEV_GAMEPAD, "GamepadSelect", "Select");
        ocha_input(env, OCHA_ACT_MENU, OCHA_DEV_GAMEPAD, "GamepadStart", "Start");
        ocha_ui(env, {ocha_button(OCHA_ACT_CONFIRM, "A"), ocha_button(OCHA_ACT_BACK, "B"),
                      ocha_button(OCHA_ACT_USER, "X"), ocha_button(OCHA_ACT_USER + 1, "Y"),
                      ocha_button(OCHA_ACT_MENU, "Start"), ocha_button(OCHA_ACT_USER + 2, "Select"),
                      ocha_button(OCHA_ACT_LEFT, "左"), ocha_button(OCHA_ACT_RIGHT, "右"),
                      ocha_button(OCHA_ACT_UP, "上"), ocha_button(OCHA_ACT_DOWN, "下"),
                      ocha_button(OCHA_ACT_QSAVE, "快存"), ocha_button(OCHA_ACT_QLOAD, "快读"),
                      out.gpu.fillModeControl()});
        step();
        if (ended) return -1;
        out.present(av.geometry.aspect);
        return ocha_request_frames(env, true);
    }
    int onStop(ocha_session, ocha_event) {
        close();
        return 0;
    }
    int onConfig(ocha_session env, ocha_event e) {
        if (out.gpu.handleFillConfig(e->action, e->value)) {
            ocha_ui(env, {ocha_button(OCHA_ACT_CONFIRM, "A"), ocha_button(OCHA_ACT_BACK, "B"),
                          ocha_button(OCHA_ACT_USER, "X"), ocha_button(OCHA_ACT_USER + 1, "Y"),
                          ocha_button(OCHA_ACT_MENU, "Start"), ocha_button(OCHA_ACT_USER + 2, "Select"),
                          ocha_button(OCHA_ACT_LEFT, "左"), ocha_button(OCHA_ACT_RIGHT, "右"),
                          ocha_button(OCHA_ACT_UP, "上"), ocha_button(OCHA_ACT_DOWN, "下"),
                          ocha_button(OCHA_ACT_QSAVE, "快存"), ocha_button(OCHA_ACT_QLOAD, "快读"),
                          out.gpu.fillModeControl()});
            out.present(av.geometry.aspect);
        }
        return 0;
    }
    int onSurface(ocha_session env, ocha_event e) {
        if (phase != Phase::Loaded) return 0;
        if (!out.attach(env, e->window, paused)) return -1;
        out.present(av.geometry.aspect);
        return 0;
    }
    int onPause(ocha_session, ocha_event) {
        paused = true;
        held = pulse = touch = 0;
        if (audio.enable) audio.enable(false);
        out.stopAudio();
        persist(false);
        return 0;
    }
    int onResume(ocha_session, ocha_event) {
        paused = false;
        if (audio.enable) audio.enable(true);
        out.startAudio();
        return 0;
    }
    int onFrame(ocha_session env, ocha_event e) {
        if (paused || ended) return ocha_request_frames(env, false);
        elapsed += std::clamp(double(e->dt), 0.0, 0.1) * av.fps;
        const int count = int(elapsed + 0.000001);
        elapsed -= count;
        for (int i = 0; i < count && !ended; ++i) step();
        if (count) out.present(av.geometry.aspect);
        return ocha_request_frames(env, !ended);
    }
    int onDown(ocha_session, ocha_event e) {
        touch = pad(e->x, e->y);
        pulse |= touch;
        return 0;
    }
    int onCancel(ocha_session, ocha_event) {
        touch = pulse = 0;
        return 0;
    }
    int onTouch(ocha_session, ocha_event e) {
        if (!touch) pulse |= pad(e->x, e->y);
        touch = 0;
        return 0;
    }
    int onInput(ocha_session env, ocha_event e) {
        auto mask = button(e);
        if (e->phase == OCHA_PHASE_DOWN) { held |= mask; pulse |= mask; }
        else {
            if (e->phase == OCHA_PHASE_UP && !(held & mask)) pulse |= mask;
            if (e->phase == OCHA_PHASE_CANCEL) pulse &= ~mask;
            held &= ~mask;
        }
        if (e->phase != OCHA_PHASE_UP) return 0;
        bool restore = e->action == OCHA_ACT_LOAD || e->action == OCHA_ACT_QLOAD;
        if (restore || e->action == OCHA_ACT_SAVE || e->action == OCHA_ACT_QSAVE) {
            bool ok = snapshot(restore);
            ocha_notify(env, OCHA_NOTICE_MESSAGE, ok ? (restore ? "已读档" : "已存档")
                : "快存或读档不可用，请使用游戏内存档");
        }
        return 0;
    }
};
} // namespace ocha::retro
