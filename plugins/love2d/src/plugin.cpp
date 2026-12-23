#include "web.hpp"
#include "formats.hpp"
#include "player.hpp"

constexpr ModuleSpec spec{"love2d", "LOVE (Love2D)", {
    ocha_create_detector("main.lua", "Love2D project", ocha_companion("conf.lua"), ocha_min_size(1)),
    ocha_create_detector(".love", "Love2D ZIP", ocha_signature("PK\003\004"), ocha_preview()),
    ocha_create_detector(".lutro", "Lutro ZIP", ocha_signature("PK\003\004"), ocha_preview()),
    ocha_create_detector("main.lua", "Lutro", ocha_contains("lutro.")),
    ocha_create_detector("main.lua", "LÖVE", ocha_contains("love.")),
}, webPages};

OCHA_MODULE("love2d", OCHA_ENGINE, ocha_register_player<Runtime>)
