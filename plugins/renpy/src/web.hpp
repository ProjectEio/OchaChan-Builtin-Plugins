#pragma once
#include <ocha.h>

static constexpr OchaDetector webPages[] = {
    ocha_web_page("renpy.js", "", "renpy"),
    ocha_web_page("renpy-web", "", "canvas"),
    ocha_web_page("renpy.wasm", "", "canvas"),
};
