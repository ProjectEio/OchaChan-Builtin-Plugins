#include "web.hpp"
#include "formats.hpp"
#include "player.hpp"

using Runtime = defold::Runtime;

constexpr ModuleSpec spec{"defold", "Defold", {
    ocha_create_detector("game.project", "Defold project", ocha_contains("[project]"),
                         ocha_preview()),
    ocha_create_detector("game.arci", "Defold archive", ocha_companion("game.arcd"),
                         ocha_min_size(1), ocha_preview()),
}, webPages};

OCHA_MODULE("defold", OCHA_ENGINE, ocha_register_player<Runtime>)
