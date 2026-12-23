#pragma once
#include <ocha.h>

static constexpr OchaDetector webPages[] = {
    ocha_web_page("js/rpg_core.js", "data/System.json"),
    ocha_web_page("js/rmmz_core.js", "data/System.json"),
    ocha_web_page("js/main.js", "js/rmmz_core.js", "gamefont"),
};
