#pragma once
#include "media_player.hpp"

struct Runtime : ocha::media::Player {
    int onParse(ocha_session env) {
        return parse(env, "smk", [](const uint8_t *p, uint64_t size) {
            using ocha::runtime::le;
            return le(p+4) && le(p+4) <= 8192 && le(p+8) && le(p+8) <= 8192 &&
                   le(p+12) && le(p+16) && 104ull + 5ull * le(p+12) + le(p+52) <= size;
        });
    }
};
