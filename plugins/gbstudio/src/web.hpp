#pragma once
#include <ocha.h>

static constexpr OchaDetector webPages[] = {
    ocha_web_page("binjgb.js", "", "game.gb"),
    ocha_web_page("gbstudio", "rom/game.gb"),
};
