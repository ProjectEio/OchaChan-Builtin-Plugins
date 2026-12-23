#pragma once
#include <ocha.h>

static constexpr OchaDetector webPages[] = {
    ocha_web_page("<tw-storydata", "", "<tw-passagedata"),
    ocha_web_page("id=\"storearea\"", "", "tiddler="),
};
