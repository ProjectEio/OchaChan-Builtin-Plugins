#pragma once
#include <ocha.h>

static constexpr OchaDetector webPages[] = {
    ocha_web_page("pico8_buttons", "", "canvas"),
    ocha_web_page("pico8_gpio", "", "canvas"),
    ocha_web_page("pico-8", "", "pico8"),
};
