#include "formats.hpp"
#include "player.hpp"

using Runtime = advhd::Runtime;

constexpr ModuleSpec spec{
    "advhd",
    "WillPlus / AdvHD",
    {
        ocha_create_detector("Rio.arc", "WillPlus ARC", ocha_companion("Chip.arc"),
                             ocha_min_size(1), ocha_preview()),
        ocha_create_detector("Script.arc", "WillPlus ARC", ocha_companion("Chip.arc"),
                             ocha_min_size(1), ocha_preview()),
    }};

OCHA_MODULE("advhd", OCHA_ENGINE, ocha_register_player<Runtime>)
