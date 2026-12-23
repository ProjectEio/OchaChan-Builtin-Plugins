#pragma once
#include "web_assets.hpp"

static constexpr OchaDetector webPages[] = {
    ocha_web_page("pygbag", "", "<canvas", OCHA_HTML_PARSE),
};

namespace ocha::web {
inline bool pygbag(const string &root, const string &html, const string &body) {
    auto loader = reference(html, body, "pythons.js");
    auto file = reference(html, body, ".apk");
    if (loader.empty() || file.empty() || !runtimeBeside(root, loader)) return false;
    return readHead(root + file, 4) == "PK\003\004";
}
} // namespace ocha::web
