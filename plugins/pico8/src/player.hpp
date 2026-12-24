#pragma once
#include "retro_player.hpp"
#include <string_view>

struct Runtime : ocha::retro::Player {
    Runtime() : Player("ocha_retro8") {}

    int onParse(ocha_session env) {
        auto file = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha::retro::read(env, file, bytes, 2u << 20)) return OCHA_DECLINED;
        std::string_view text(reinterpret_cast<const char *>(bytes.data()), bytes.size());
        if (ocha_suffix(file, ".p8.png")) {
            static constexpr uint8_t header[] = {0,0,0,13,'I','H','D','R',0,0,0,160,0,0,0,205,8,6};
            if (bytes.size() < 64 || memcmp(bytes.data() + 8, header, sizeof(header)) ||
                text.find("IDAT") == text.npos || text.find("IEND") == text.npos)
                return OCHA_DECLINED;
            ocha_set(env, OCHA_FIELD_COVER, file);
        } else {
            size_t lua = text.find("\n__lua__");
            if (!text.starts_with("pico-8 cartridge") || lua == text.npos ||
                text.find_first_not_of(" \r\n\t", lua + 8) == text.npos)
                return ocha_index_game(env);
        }
        return accept(env, "Retro8", "PICO-8");
    }
};
