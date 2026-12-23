#pragma once
#include <ocha.h>

static constexpr OchaDetector webPages[] = {
    ocha_web_page("godot_config", "", "new engine("),
    ocha_web_page("godot_engine", "index.pck"),
    ocha_web_page("new engine(", "index.pck", "startgame("),
};
