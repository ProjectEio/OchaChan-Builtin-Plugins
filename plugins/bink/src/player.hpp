#pragma once
#include "media_player.hpp"

struct Runtime : ocha::media::Player {
    int onParse(ocha_session env) {
        return parse(env, "bink", [](const uint8_t *p, uint64_t size) {
            using ocha::runtime::le;
            return size >= 48 && p[3] >= 'b' && p[3] <= 'i' && le(p+4) + 8ull <= size &&
                   le(p+8) && le(p+8) <= 1000000 && le(p+20) && le(p+24) &&
                   le(p+20) <= 8192 && le(p+24) <= 8192 && le(p+28) && le(p+32);
        });
    }
};
