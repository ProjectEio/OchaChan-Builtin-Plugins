#pragma once
#include "retro_player.hpp"

struct Runtime : ocha::retro::Player {
    Runtime() : Player("ocha_tic80") {}

    bool cartridge() const {
        bool code = false;
        for (size_t i = 0; i < bytes.size();) {
            if (bytes.size() - i < 4) return false;
            auto type = bytes[i] & 31;
            size_t length = bytes[i + 1] | (bytes[i + 2] << 8);
            if ((type == 5 || type == 19) && length == 0) length = 65536;
            i += 4;
            if (length > bytes.size() - i || !type) return false;
            if (type == 5 || (type == 16 && length > 4 && bytes[i] == 0x78)) code = true;
            i += length;
        }
        return code;
    }
    int onParse(ocha_session env) {
        if (!ocha::retro::read(env, ocha_get(env, OCHA_FIELD_ENTRY), bytes, 4u << 20))
            return OCHA_DECLINED;
        if (!cartridge()) {
            if (ocha_equal(ocha_get(env, OCHA_FIELD_FORMAT), "TIC-80 cart")) return OCHA_DECLINED;
            return ocha_index_game(env);
        }
        return accept(env, "TIC-80", "TIC-80 cart");
    }
};
