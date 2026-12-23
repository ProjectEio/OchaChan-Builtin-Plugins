#pragma once
#include <ocha.h>

static constexpr OchaDetector webPages[] = {
    ocha_web_page("ink.js", "", "story.js"),
    ocha_web_page("ink-full.js", "", "story.js"),
    ocha_web_page("ink.min.js", "", "story.js"),
    ocha_web_page("ink.js", "main.js", "main.js"),
};
