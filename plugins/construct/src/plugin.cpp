#include "web.hpp"
#include "formats.hpp"
#include "player.hpp"

using Runtime = construct::Runtime;

constexpr ModuleSpec spec{
    "construct",
    "Construct",
    {
        ocha_create_detector(".c3proj", "Construct 3 project",
                             ocha_contains("\"projectFormatVersion\"")),
        ocha_create_detector("c3runtime.js", "Construct 3", ocha_contains("Construct"),
                             ocha_preview()),
        ocha_create_detector("c2runtime.js", "Construct 2", ocha_contains("cr_createRuntime"),
                             ocha_preview()),
        ocha_create_detector("data.json", "Construct 3 export",
                             ocha_companion("scripts/c3runtime.js"), ocha_min_size(1)),
    },
    webPages};

OCHA_MODULE("construct", OCHA_ENGINE, ocha_register_player<Runtime>)
