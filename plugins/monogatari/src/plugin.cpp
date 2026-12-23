#include "web.hpp"
#include "formats.hpp"
#include "player.hpp"

using Runtime = monogatari::Runtime;

constexpr ModuleSpec spec{"monogatari", "Monogatari", {
    ocha_create_detector("js/script.js", "Monogatari script", ocha_contains("monogatari.script"),
                         ocha_preview()),
    ocha_create_detector("js/script.js", "Monogatari legacy", ocha_companion("js/monogatari.js"),
                         ocha_contains("var script"), ocha_preview()),
    ocha_create_detector("js/script.js", "Monogatari HTML", ocha_companion("index.html"),
                         ocha_min_size(1), ocha_preview()),
    ocha_create_detector("monogatari.js", "Monogatari", ocha_contains("Monogatari"), ocha_preview()),
}, webPages};

OCHA_MODULE("monogatari", OCHA_ENGINE, ocha_register_player<Runtime>)
