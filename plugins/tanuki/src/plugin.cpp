#include "formats.hpp"
#include "player.hpp"

using Runtime = tanuki::Runtime;

constexpr ModuleSpec spec{
    "tanuki",
    "Tanuki Soft",
    {
        ocha_create_detector("datascn.tac", "Tanuki TAC", ocha_companion("datapic.tac"),
                             ocha_min_size(1), ocha_preview()),
        ocha_create_detector(".csv", "Tanuki CSV", ocha_contains("%text%"), ocha_min_size(6),
                             ocha_preview()),
    }};

OCHA_MODULE("tanuki", OCHA_ENGINE, ocha_register_player<Runtime>)
