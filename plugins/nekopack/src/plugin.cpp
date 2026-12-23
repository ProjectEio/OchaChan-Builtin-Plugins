#include "formats.hpp"
#include "player.hpp"

constexpr ModuleSpec spec{
    "nekopack",
    "NEKOPACK / Rosebleu",
    {
        ocha_create_detector("script/start.txt", "NEKOPACK V3",
                             ocha_companion("script/voicemap.txt"), ocha_contains(":"),
                             ocha_min_size(1), ocha_preview()),
        ocha_create_detector(".dat", ocha_signature("NEKOPACK"), ocha_preview()),
    }};

using Runtime = nekopack::Runtime;
OCHA_MODULE("nekopack", OCHA_ENGINE, ocha_register_player<Runtime>)
