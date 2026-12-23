#pragma once
#include <ocha.h>
#include "web_support.hpp"

namespace monogatari {
// A browser export loads both the original runtime and the scenario. A bare
// scenario or a stray HTML file is still handled by the native parser.
inline bool browserProject(const std::string &root) {
    using namespace ocha::web;
    auto html = readText(root + "index.html", 16u << 20);
    bool runtime = false, script = false;
    auto check = [&](string_view file) {
        auto name = file.substr(file.rfind('/') + 1);
        runtime |= name == "monogatari.js" || name == "monogatari.min.js";
        script |= file == "js/script.js";
    };
    return scripts(html, asciiLower(html), root, check) && runtime && script &&
           !readText(root + "js/script.js", 12u << 20).empty();
}
} // namespace monogatari

static constexpr OchaDetector webPages[] = {
    ocha_web_page("monogatari.js", "js/script.js"),
    ocha_web_page("monogatari.min.js", "js/script.js"),
};
