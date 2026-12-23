#include "web.hpp"
#include "formats.hpp"
#include "player.hpp"

constexpr ModuleSpec spec{"tic80", "TIC-80", {
    ocha_create_detector(".tic", "TIC-80 Lua", ocha_contains("-- title:"), ocha_preview()),
    ocha_create_detector(".tic", "TIC-80 JS", ocha_contains("// title:"), ocha_preview()),
    ocha_create_detector(".tic", "TIC-80 cart", ocha_min_size(8)),
}, webPages};

OCHA_MODULE("tic80", OCHA_ENGINE, ocha_register_player<Runtime>)
