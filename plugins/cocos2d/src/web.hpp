#pragma once
#include <ocha.h>

static constexpr OchaDetector webPages[] = {
    ocha_web_page("cocos2d-js", "main.js"),
    ocha_web_page("gamecanvas", "src/settings.js", "main.js"),
    ocha_web_page("cocos creator", "application.js"),
};
