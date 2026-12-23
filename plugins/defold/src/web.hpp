#pragma once
#include <ocha.h>

static constexpr OchaDetector webPages[] = {
    ocha_web_page("dmloader.js", "", "engine_loader"),
    ocha_web_page("dmloader.js", "", "module."),
};
