#pragma once
#include "runtime/godot_pck.hpp"
#include "formats.hpp"
#include <string>
#include <string_view>
#include <unordered_set>
#if defined(__ANDROID__)
#include <sys/stat.h>
#endif

namespace ocha::brotato {
inline constexpr char header[] = "GDPC\1\0\0\0\3\0\0\0\7\0\0\0";

inline bool project(FILE *file) {
    using namespace ocha::pack;
    if (!runtime::seekOffset(file, 0, SEEK_END)) return false;
    const auto size = runtime::tellOffset(file);
    char magic[sizeof(header) - 1];
    MountedPack pack;
    if (!readExactAt(file, 0, magic, sizeof(magic)) || memcmp(magic, header, sizeof(magic)) ||
        !mountGodotPck(file, size, pack)) return false;
    const auto directoryEnd = runtime::tellOffset(file);
    bool settings = false, main = false, platform = false, local = false;
    std::unordered_set<std::string_view> seen;
    for (const auto &entry : pack.entries) {
        const std::string_view path(entry.name);
        if (entry.offset < directoryEnd || !seen.insert(path).second ||
            path.starts_with('/') || path.ends_with('/') || path.find('\0') != path.npos ||
            path.find_first_of(":\\") != path.npos || path.find("../") != path.npos ||
            path.ends_with("/..") || path == ".." || path.ends_with(".gdnlib") ||
            path.ends_with(".gdns") || path.ends_with(".dll") || path.ends_with(".so")) return false;
        char prefix[8];
        if (path == "project.binary") {
            settings = entry.size >= 8 && readExactAt(file, entry.offset, prefix, 8) &&
                       !memcmp(prefix, "ECFG", 4);
        } else if (path.ends_with(".gdc")) {
            if (entry.size < 24 || !readExactAt(file, entry.offset, prefix, 8) ||
                memcmp(prefix, "GDSC\015\0\0\0", 8)) return false;
            if (path == "singletons/platforms/platform.gdc") platform = true;
            if (path == "singletons/platforms/local.gdc") local = true;
        } else if (path == "pause.tscn") {
            main = entry.size >= 8 && readExactAt(file, entry.offset, prefix, 8) &&
                   !memcmp(prefix, "[gd_scen", 8);
        }
    }
    return settings && main && platform && local;
}

struct Player {
    using Dispatch = int (*)(void **, const OchaEvent *, const char *, const char *);
    std::string pack;
    std::string runtimePath;
    ocha_session host = nullptr;
    void *library = nullptr;
    void *game = nullptr;
    Dispatch dispatch = nullptr;
    bool paused = false, ended = false;

    static bool installed(const std::string &path) {
#ifdef __ANDROID__
        struct stat info{};
        return !lstat(path.c_str(), &info) && S_ISREG(info.st_mode) && info.st_size > 64;
#else
        (void)path;
        return false;
#endif
    }

    int onParse(ocha_session env) {
        const std::string entry = ocha_get(env, OCHA_FIELD_ENTRY);
        char path[4096];
        if (!runtime::joinPath(path, sizeof(path), ocha_data_dir(env), entry.c_str())) return OCHA_DECLINED;
        auto *file = runtime::openBinary(path, "rb");
        if (!file) return OCHA_DECLINED;
        const bool valid = project(file);
        fclose(file);
        if (!valid) return ocha_index_only(env, "需要完整的电脑版 Brotato.pck（Godot 3.7，GDScript 13）");
        const std::string folder = ocha_plugin_dir(env);
        runtimePath = folder + "/libgodo3_android.so";
        if (folder.empty() || !installed(runtimePath) || !installed(folder + "/libbrotato_deps.so"))
            return ocha_index_only(env, "缺少插件运行库，请安装完整的 brotato.zip");
        pack = path;
        return ocha_set_entry(env, entry.c_str(), "土豆兄弟", "Brotato PCK", entry.c_str());
    }

    int onStart(ocha_session env, ocha_event) {
        if (pack.empty() || host) return OCHA_API_ERROR;
        host = env;
        return ocha_request_frames(env, true);
    }

    // Ocha invokes START only on the selected runner. The first attached frame
    // opens the private runtime. Its $ORIGIN runpath resolves the sibling shim.
    int onFrame(ocha_session env, ocha_event event) {
        if (ended || paused) return ocha_request_frames(env, false);
        if (ocha_window(env) && host) {
            if (!library) {
                library = ocha_lib_open(host, runtimePath.c_str());
                dispatch = reinterpret_cast<Dispatch>(ocha_lib_sym(host, library, "brotato_event_v1"));
                if (!dispatch) {
                    stop();
                    return OCHA_API_ERROR;
                }
            }
            const bool first = !game;
            OchaEvent frame = *event;
            frame.window = ocha_window(env);
            const int result = dispatch(&game, &frame, pack.c_str(), ocha_save_dir(env));
            if (result) {
                stop();
                if (result < 0) return OCHA_API_ERROR;
                ocha_notify(env, OCHA_NOTICE_MESSAGE, "本局已退出，请返回游戏库");
            } else if (first && game) {
                ocha_notify(env, OCHA_NOTICE_READY, "1");
            }
        }
        return ocha_request_frames(env, !ended);
    }

    int forward(ocha_event event) {
        return game ? dispatch(&game, event, nullptr, nullptr) : 0;
    }
    int onSurface(ocha_session, ocha_event event) { return forward(event); }
    int onDown(ocha_session, ocha_event event) { return forward(event); }
    int onTouch(ocha_session, ocha_event event) { return forward(event); }
    int onCancel(ocha_session, ocha_event event) { return forward(event); }
    int onInput(ocha_session, ocha_event event) { return forward(event); }
    int onBack(ocha_session, ocha_event event) { return forward(event); }
    int onPause(ocha_session, ocha_event event) {
        paused = true;
        return forward(event);
    }
    int onResume(ocha_session, ocha_event event) {
        paused = false;
        return forward(event);
    }
    void stop() {
        if (game) dispatch(&game, nullptr, nullptr, nullptr);
        if (library) ocha_lib_close(host, library);
        library = nullptr;
        dispatch = nullptr;
        ended = true;
    }
    int onStop(ocha_session, ocha_event) { stop(); return 0; }
    ~Player() { stop(); }
};
} // namespace ocha::brotato
