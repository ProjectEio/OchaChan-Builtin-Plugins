#include "formats.hpp"
#include "player.hpp"

using Runtime = fvp::Runtime;

constexpr ModuleSpec spec{
    "fvp",
    "Favorite (FVP)",
    {
        ocha_create_detector(".hcb", "Favorite HCB", ocha_companion("data.bin"), ocha_min_size(20)),
        ocha_create_detector(".hcb", "Favorite HCB", ocha_contains("TextPrint"), ocha_min_size(20)),
        ocha_create_detector("graph.bin", "FVP archive", ocha_companion("data.bin"),
                             ocha_min_size(1), ocha_preview()),
        ocha_create_detector("data.bin", "FVP archive", ocha_companion("voice.bin"),
                             ocha_min_size(1), ocha_preview()),
    }};

OCHA_MODULE("fvp", OCHA_ENGINE, ocha_register_player<Runtime>)
