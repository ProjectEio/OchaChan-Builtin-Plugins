#pragma once
#include "media_player.hpp"

struct Runtime : ocha::media::Player {
    int onParse(ocha_session env) {
        const char *entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (ocha_suffix(entry, ".adx")) {
            return parse(env, "adx", [](const uint8_t *p, uint64_t size) {
                auto offset = (uint32_t(p[2]) << 8) + p[3] + 4;
                return offset >= 20 && offset < size && p[4] == 3 && p[5] == 18 && p[6] == 4 &&
                       p[7] && p[7] <= 8 && ocha::runtime::be(p+8) && ocha::runtime::be(p+12);
            });
        }
        if (ocha_suffix(entry, ".hca")) {
            return parse(env, "hca", [](const uint8_t *p, uint64_t size) {
                auto offset = (uint32_t(p[6]) << 8) + p[7];
                return offset >= 24 && offset < size && !memcmp(p+8, "fmt\0", 4) && p[12] && p[12] <= 8;
            });
        }
        if (ocha_suffix(entry, ".usm")) {
            return parse(env, "usm", [](const uint8_t *p, uint64_t size) {
                auto chunk = ocha::runtime::be(p+4);
                return chunk > 24 && chunk + 8ull <= size && !memcmp(p+32, "@UTF", 4);
            });
        }
        return ocha_index_game(env, inspectHeader);
    }
};
