#pragma once
#include <ocha.h>

static constexpr OchaDetector webPages[] = {
    ocha_web_page("js/vnm.js", "data/System.json"),
    ocha_web_page("visual novel maker", "data/System.json"),
};
