#pragma once
#include "web_assets.hpp"

static constexpr OchaDetector webPages[] = {
    ocha_web_page("ruffle.js", "", ".swf", OCHA_HTML_PARSE),
};

namespace ocha::web {
inline bool ruffle(const string &root, const string &html, const string &body) {
    auto loader = reference(html, body, "ruffle.js");
    auto movie = reference(html, body, ".swf");
    if (loader.empty() || movie.empty() || !runtimeBeside(root, loader, "core.ruffle.")) return false;
    const auto bytes = readHead(root + movie, 8);
    if (bytes.size() != 8) return false;
    const auto *head = reinterpret_cast<const unsigned char *>(bytes.data());
    return (head[0] == 'F' || head[0] == 'C' || head[0] == 'Z') &&
           head[1] == 'W' && head[2] == 'S' && head[3] && (head[7] || head[6] || head[5] || head[4] >= 12);
}
} // namespace ocha::web
