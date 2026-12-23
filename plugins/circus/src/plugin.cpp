#include "formats.hpp"
#include "player.hpp"

using Runtime = circus::Runtime;

constexpr ModuleSpec spec{
    "circus",
    "Circus",
    {
        ocha_create_detector(".mes", ocha_signature("#ADV_TXT"), ocha_preview()),
        ocha_create_detector(".adv", ocha_signature("#ADV_TXT"), ocha_preview()),
        ocha_create_detector(".txt", ocha_signature("#ADV_TXT"), ocha_preview()),
        ocha_create_detector("data.pck", "Circus PCK", ocha_companion("mes.pck"), ocha_min_size(1),
                             ocha_preview()),
    }};

OCHA_MODULE("circus", OCHA_ENGINE, ocha_register_player<Runtime>)
