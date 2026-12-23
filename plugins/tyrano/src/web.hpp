#pragma once
#include <ocha.h>

static constexpr OchaDetector webPages[] = {
    ocha_web_page("tyrano/tyrano", "tyrano/tyrano.js"),
    ocha_web_page("tyrano_base", "data/scenario/first.ks"),
};
