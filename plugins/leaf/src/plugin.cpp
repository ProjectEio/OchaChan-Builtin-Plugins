#include "formats.hpp"
#include "player.hpp"

using Runtime = leaf::Runtime;

constexpr ModuleSpec spec{
    "leaf",
    "Leaf / Aquaplus",
    {
        ocha_create_detector("SCN000.dat", "Leaf SCN", ocha_min_size(16)),
        ocha_create_detector(".pak", "Leaf KCAP", ocha_signature("KCAP")),
        ocha_create_detector(".a", "Leaf", ocha_signature("\036\257"), ocha_preview()),
        ocha_create_detector(".pak", "Leaf", ocha_signature("\036\257"), ocha_preview()),
    }};

OCHA_MODULE("leaf", OCHA_ENGINE, ocha_register_player<Runtime>)
