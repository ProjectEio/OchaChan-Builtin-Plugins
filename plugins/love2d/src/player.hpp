#pragma once
#include "retro_player.hpp"
#include <string_view>

struct Runtime : ocha::retro::Player {
    Runtime() : Player("ocha_lutro") {}

    static bool archive(const std::vector<uint8_t> &data) {
        auto u16 = [&](size_t i) -> size_t { return data[i] | (data[i+1] << 8); };
        auto u32 = [&](size_t i) { return u16(i) | (u16(i+2) << 16); };
        if (data.size() < 22) return false;
        for (size_t i = data.size() - 22; ; --i) {
            if (u32(i) == 0x06054b50 && i + 22 + u16(i+20) == data.size()) {
                size_t pos = u32(i+16);
                if (pos > i || u32(i+12) != i - pos) return false;
                bool main = false;
                for (size_t n = 0; n < u16(i+10); ++n) {
                    if (pos > i || i - pos < 46 || u32(pos) != 0x02014b50 || (u16(pos+8) & 1))
                        return false;
                    size_t len = u16(pos+28), next = pos + 46 + len + u16(pos+30) + u16(pos+32);
                    if (next > i) return false;
                    if (len == 8 && !memcmp(&data[pos+46], "main.lua", 8) && u32(pos+24)) main = true;
                    pos = next;
                }
                return main && pos == i;
            }
            if (!i || data.size() - i >= 65557) return false;
        }
    }
    int onParse(ocha_session env) {
        const char *entry = ocha_get(env, OCHA_FIELD_ENTRY);
        bool lua = ocha_suffix(entry, "main.lua");
        std::vector<uint8_t> data;
        if (!ocha::retro::read(env, entry, data, lua ? 2u << 20 : 64u << 20)) return ocha_index_game(env);
        if (lua) {
            std::string_view text(reinterpret_cast<const char *>(data.data()), data.size());
            if (text.find("love.") == text.npos && text.find("lutro.") == text.npos)
                return ocha_index_game(env);
        } else if (!archive(data)) return ocha_index_game(env);
        return accept(env, "Lutro", "LÖVE / Lutro");
    }
};
