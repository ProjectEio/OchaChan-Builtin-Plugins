#pragma once
#include <ocha.h>

static constexpr OchaDetector webPages[] = {
    ocha_web_page("createunityinstance(", "", "loader.js"),
    ocha_web_page("unityloader.instantiate(", "", "unityloader.js"),
};
