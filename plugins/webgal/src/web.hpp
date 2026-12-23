#pragma once
#include <ocha.h>

static constexpr OchaDetector webPages[] = {
    ocha_web_page("webgal", "game/scene/start.txt"),
    ocha_web_page("id=\"root\"", "game/scene/start.txt", "assets/"),
};
