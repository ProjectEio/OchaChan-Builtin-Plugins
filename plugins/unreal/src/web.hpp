#pragma once
#include "web_assets.hpp"

static constexpr OchaDetector webPages[] = {
    ocha_web_page(".ue4.js", "", "<canvas", OCHA_HTML_PARSE),
};

namespace ocha::web {
inline bool unreal(const string &root, const string &html, const string &body) {
    string loader = reference(html, body, ".ue4.js");
    if (loader.empty() || !regular(root, loader)) return false;
    string stem = loader.substr(0, loader.size() - 7);
    return regular(root, stem + ".data") && regular(root, stem + ".data.js") &&
           regular(root, stem + ".js") && wasm(root, stem + ".wasm");
}
} // namespace ocha::web
