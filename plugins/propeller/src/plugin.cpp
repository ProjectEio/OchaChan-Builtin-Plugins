#include "formats.hpp"
#include "player.hpp"

using Runtime = propeller::Runtime;

constexpr ModuleSpec spec{
    "propeller",
    "Propeller",
    {
        ocha_create_detector(".msc", "Propeller MSC", ocha_signature("\0\0"), ocha_min_size(16)),
        ocha_create_detector(".dat", ocha_signature("PAK0"), ocha_preview()),
    }};

OCHA_MODULE("propeller", OCHA_ENGINE, ocha_register_player<Runtime>)
