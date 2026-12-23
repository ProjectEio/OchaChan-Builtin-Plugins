#include "web.hpp"
#include "player.hpp"

constexpr ModuleSpec spec{"bitsy", "Bitsy", {
    ocha_create_detector(".bitsy", "Bitsy", ocha_contains("# BITSY VERSION"), ocha_preview()),
    ocha_create_detector(".txt", "Bitsy", ocha_contains("# BITSY VERSION")),
    ocha_create_detector(".html", "Bitsy HTML", ocha_contains("# BITSY VERSION"), ocha_min_size(32)),
    ocha_create_detector(".htm", "Bitsy HTML", ocha_contains("# BITSY VERSION"), ocha_min_size(32)),
}, webPages};

OCHA_MODULE("bitsy", OCHA_ENGINE, ocha_register_player<ocha::bitsy::Player>)
