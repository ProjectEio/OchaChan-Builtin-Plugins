#pragma once
#include "formats.hpp"
#include "web_support.hpp"
#include <filesystem>

namespace ocha::web {
// Resolve literal file names in HTML, keeping the original case for Android.
inline string reference(const string &html, const string &body, string_view suffix) {
    size_t pos = 0;
    while ((pos = body.find(suffix, pos)) != body.npos) {
        pos += suffix.size();
        if (pos < body.size() && !strchr("\"'?# \r\n\t<>)", body[pos])) continue;
        auto start = body.find_last_of("\"' \t\r\n>(=", pos - 1);
        if (start == string::npos || pos - start > 1025) continue;
        string path = html.substr(start + 1, pos - start - 1);
        while (path.starts_with("./")) path.erase(0, 2);
        if (relative(path)) return path;
    }
    return {};
}

inline bool wasm(const string &root, const string &path) {
    return relative(path) && readHead(root + path, 8) == string_view("\0asm\1\0\0\0", 8);
}

// Some loaders choose a versioned WASM name dynamically. Only check the
// loader's own directory, never search unrelated game folders.
inline bool runtimeBeside(const string &root, const string &loader, string_view scriptPrefix = {}) {
    if (!regular(root, loader)) return false;
    const string parent = root + loader.substr(0, loader.rfind('/') + 1);
    namespace fs = std::filesystem;
    std::error_code ec;
    bool found = false, script = scriptPrefix.empty();
    unsigned inspected = 0;
    for (fs::directory_iterator it(fs::path(reinterpret_cast<const char8_t *>(parent.c_str())), ec),
         end; !ec && it != end && ++inspected <= 2048; it.increment(ec)) {
        if (!fs::is_regular_file(it->symlink_status(ec))) continue;
        auto bytes = it->path().filename().u8string();
        string file(reinterpret_cast<const char *>(bytes.data()), bytes.size());
        if (file.ends_with(".wasm") && wasm(parent, file)) found = true;
        if (!script && file.starts_with(scriptPrefix) && file.ends_with(".js") && regular(parent, file))
            script = true;
        if (script && found) return true;
    }
    return false;
}

// Registration only supplies data. The parser runs after the host has
// checked the HTML marker and local scripts, in declaration priority order.
template <bool (*verify)(const string &, const string &, const string &)>
int registerIndex(ocha_module_env env, ocha_exports out) {
    return ocha_register_spec(env, out, [](ocha_session s) -> int {
        if (strcmp(ocha_get(s, OCHA_FIELD_STAGE), "page") != 0)
            return ocha_index_game(s);
        const string entry = ocha_get(s, OCHA_FIELD_ENTRY);
        if (!relative(entry)) return OCHA_DECLINED;
        const string path = string(ocha_data_dir(s)) + "/" + entry;
        const string html = readText(path, 16u << 20);
        if (html.empty()) return OCHA_DECLINED;
        const auto root = path.substr(0, path.rfind('/') + 1);
        return verify(root, html, asciiLower(html)) ? OCHA_READY : OCHA_DECLINED;
    });
}
} // namespace ocha::web
