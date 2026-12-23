#pragma once
#include "ocha.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

// C++20 helper for validating local HTML5 exports (kept outside pure C11 sdk/include/ocha/).
namespace ocha::web {
using std::string;
using std::string_view;

inline bool relative(string_view path) {
    return ocha_valid_path_n(path.data(), path.size());
}
inline std::filesystem::path filePath(const string &path) {
    return std::filesystem::path(reinterpret_cast<const char8_t *>(path.c_str()));
}
inline string readHead(const string &path, size_t bytes) {
    std::ifstream in(filePath(path), std::ios::binary);
    string data(bytes, 0);
    return in.read(data.data(), bytes) ? data : string{};
}
inline bool regular(const string &root, string_view path) {
    if (!relative(path)) return false;
    return readHead(root + string(path), 1).size() == 1;
}
inline string asciiLower(string text) {
    for (char &c : text)
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return text;
}
inline string readText(const string &path, size_t limit) {
    std::ifstream in(filePath(path), std::ios::binary | std::ios::ate);
    auto n = in.tellg();
    if (n <= 0 || size_t(n) > limit) return {};
    string text(size_t(n), 0);
    if (!in.seekg(0).read(text.data(), n) || text.find('\0') != text.npos) return {};
    return text;
}

inline bool launch(ocha_session s, const string &name) {
    return !ocha_set_entry(s, name.c_str(), "Android WebView", "HTML5", "local-web/1");
}

// Match whole attribute names. Keep the source URL's original case on disk.
inline string_view attribute(string_view attrs, string_view original, string_view key) {
    constexpr string_view space = " \t\r\n";
    for (auto pos = attrs.find(key); pos != attrs.npos; pos = attrs.find(key, pos + key.size())) {
        if (!pos || space.find(attrs[pos - 1]) == space.npos) continue;
        const auto eq = attrs.find_first_not_of(space, pos + key.size());
        if (eq == attrs.npos || attrs[eq] != '=') continue;
        auto start = attrs.find_first_not_of(space, eq + 1);
        if (start == attrs.npos) return original.substr(original.size());
        const char quote = attrs[start];
        const bool quoted = quote == '"' || quote == '\'';
        if (quoted) ++start;
        const auto end = quoted ? attrs.find(quote, start) : attrs.find_first_of(space, start);
        return original.substr(start, end - start);
    }
    return {};
}

inline bool executableScript(string_view attrs) {
    auto type = attribute(attrs, attrs, "type");
    type = type.substr(0, type.find_first_of(" \t\r\n;"));
    return type.empty() || type == "module" || type == "text/javascript" ||
           type == "application/javascript" || type == "text/ecmascript" ||
           type == "application/ecmascript";
}

// Validate local script references before claiming a playable export.
template<class Visit = void (*)(string_view)>
inline bool scripts(string_view html, string_view lower, const string &root,
                    Visit visit = [](string_view) {}) {
    bool found = false;
    size_t pos = 0;
    while ((pos = lower.find("<script", pos)) != lower.npos) {
        const auto end = lower.find('>', pos + 7);
        if (end == lower.npos) return false;
        const auto close = lower.find("</script", end + 1);
        const auto attrs = lower.substr(pos, end - pos);
        auto file = attribute(attrs, html.substr(pos, attrs.size()), "src");
        if (!file.data()) {
            if (close == lower.npos) return false;
            if (close > end + 24 && executableScript(attrs)) found = true;
        } else {
            file = file.substr(0, file.find_first_of("?#"));
            if (file.starts_with('/')) file.remove_prefix(1);
            while (file.starts_with("./")) file.remove_prefix(2);
            if (file.find(':') == file.npos && !file.starts_with("/")) {
                if (!regular(root, file)) return false;
                if (executableScript(attrs)) {
                    visit(file);
                    found = true;
                }
            }
        }
        if (close == lower.npos) break;
        pos = close + 8;
    }
    return found;
}
} // namespace ocha::web
