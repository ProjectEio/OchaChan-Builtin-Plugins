#include "formats.hpp"
#include "player.hpp"

using Runtime = srpgstudio::Runtime;

constexpr ModuleSpec spec{
    "srpgstudio",
    "SRPG Studio",
    {
        ocha_create_detector(".srpgs", "SRPG Studio", ocha_signature("SRPG\1\0\0\1"),
                             ocha_preview()),
        ocha_create_detector("project.srpgs", "SRPG Studio", ocha_contains("SRPG")),
        ocha_create_detector("data.dts", "SRPG Studio", ocha_companion("project.srpgs"),
                             ocha_min_size(1)),
    }};

OCHA_MODULE("srpgstudio", OCHA_ENGINE, ocha_register_player<Runtime>)
