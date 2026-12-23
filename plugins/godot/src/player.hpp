#pragma once
#include "formats.hpp"
#include "runtime/io.hpp"
#include <string>
#include <string_view>

namespace ocha::godot {
using namespace ocha::runtime;

inline uint64_t offset64(const u8 *p) {
    return le(p) | (uint64_t(le(p + 4)) << 32);
}

// Read only the standard standalone PCK directory. Packed scene loading,
// resources, scripting, rendering and input are handled by the Godot runtime.
inline bool project(FILE *f) {
    u8 header[40];
    if (!seekOffset(f, 0, SEEK_END)) return false;
    auto size = tellOffset(f);
    if (size < 104 || !seekOffset(f, 0, SEEK_SET) ||
        fread(header, 1, sizeof(header), f) != sizeof(header) || memcmp(header, "GDPC", 4)) return false;
    auto version = le(header + 4);
    if ((version != 2 && version != 3) || le(header + 8) != 4 || le(header + 12) > 5 ||
        (le(header + 20) & ~2u)) return false;
    auto base = offset64(header + 24);
    auto directory = version == 2 ? 96ull : offset64(header + 32);
    if (base > size || directory < 40 || directory > size - 4 || !seekOffset(f, directory, SEEK_SET))
        return false;
    u8 record[36];
    if (fread(record, 1, 4, f) != 4) return false;
    auto count = le(record);
    if (!count || count > 500000 || count > (size - directory - 4) / 40) return false;
    bool scene = false, settings = false;
    for (u32 i = 0; i < count; ++i) {
        if (fread(record, 1, 4, f) != 4) return false;
        auto length = le(record);
        char name[4097]{};
        if (!length || length > sizeof(name) - 1 || fread(name, 1, length, f) != length ||
            fread(record, 1, sizeof(record), f) != sizeof(record)) return false;
        std::string_view path(name);
        if (path.starts_with("res://")) path.remove_prefix(6);
        if (path.empty() || path.front() == '/' || path.find(':') != path.npos ||
            path.find('\\') != path.npos || path.find("../") != path.npos ||
            path.ends_with(".gdextension") || path.ends_with(".so") || path.ends_with(".cs") ||
            path.ends_with(".dll") || le(record + 32)) return false;
        auto offset = offset64(record), bytes = offset64(record + 8);
        if (offset > size - base || bytes > size - base - offset) return false;
        if (path == "project.binary" || path == "project.godot") {
            auto resume = tellOffset(f);
            if (bytes < 8 || !seekOffset(f, base + offset, SEEK_SET)) return false;
            char config[1024];
            auto got = fread(config, 1, bytes < sizeof(config) ? size_t(bytes) : sizeof(config), f);
            if (path == "project.binary") settings = got >= 8 && !memcmp(config, "ECFG", 4);
            else settings = std::string_view(config, got).find("config_version=5") != std::string_view::npos;
            if (!settings || !seekOffset(f, resume, SEEK_SET)) return false;
        }
        if (bytes && (path.ends_with(".tscn") || path.ends_with(".scn"))) scene = true;
    }
    return settings && scene;
}

struct Player {
    int onParse(ocha_session env) {
        std::string entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_suffix(entry.c_str(), ".pck")) return ocha_index_game(env);
        char path[4096];
        if (!joinPath(path, sizeof(path), ocha_data_dir(env), entry.c_str())) return OCHA_DECLINED;
        auto f = openBinary(path, "rb");
        if (!f) return OCHA_DECLINED;
        // Let a game-specific player handle the 3.x pack in either plugin order.
        const auto leaf = entry.rfind('/') + 1;
        if (entry.size() - leaf == sizeof("brotato.pck") - 1 && ocha_suffix(entry.c_str(), "brotato.pck")) {
            char prefix[16];
            if (fread(prefix, 1, sizeof(prefix), f) == sizeof(prefix) &&
                !memcmp(prefix, "GDPC\1\0\0\0\3\0\0\0\7\0\0\0", sizeof(prefix))) {
                fclose(f);
                return OCHA_DECLINED;
            }
        }
        bool valid = project(f);
        fclose(f);
        if (!valid) return ocha_index_only(env, "需要完整的 Godot 4.0–4.5 独立 PCK，包含项目设置和场景，不依赖外部扩展");
        if (!ocha_lib_path(env, "libgodot_android.so")) return ocha_index_only(env, "缺少 Godot Android 运行库");
        return ocha_set_entry(env, entry.c_str(), "Godot 4.5.1", "Godot PCK", entry.c_str());
    }
    int onStart(ocha_session h, ocha_event) {
        return ocha_open_player(h, ocha_get(h, OCHA_FIELD_ENTRY));
    }
};
} // namespace ocha::godot
