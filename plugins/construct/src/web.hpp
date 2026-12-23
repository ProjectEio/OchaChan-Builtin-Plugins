#pragma once
#include <ocha.h>

static constexpr OchaDetector webPages[] = {
    ocha_web_page("c2runtime.js", "c2runtime.js"),
    ocha_web_page("scripts/main.js", "scripts/c3runtime.js"),
    ocha_web_page("c3runtime.js", "data.json"),
};
