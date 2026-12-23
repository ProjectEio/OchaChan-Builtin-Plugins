#include "web.hpp"
#include "formats.hpp"
#include "player.hpp"

constexpr ModuleSpec spec{"pico8", "PICO-8", {
    ocha_create_detector(".p8", "PICO-8 cart", ocha_contains("pico-8 cartridge"), ocha_preview()),
    ocha_create_detector(".p8.png", "PICO-8 PNG", ocha_signature("\211PNG\015\012\032\012"),
                         ocha_preview()),
}, webPages};

OCHA_MODULE("pico8", OCHA_ENGINE, ocha_register_player<Runtime>)
