#include "formats.hpp"
#include "player.hpp"

using Runtime = liarsoft::Runtime;

constexpr ModuleSpec spec{
    "liarsoft",
    "Liar-soft",
    {
        ocha_create_detector(".gsc", "codeX RScript", ocha_min_size(36), ocha_contains("\x51")),
        ocha_create_detector(".xfl", "Liar XFL", ocha_signature("LB\001\000"), ocha_preview()),
    }};

OCHA_MODULE("liarsoft", OCHA_ENGINE, ocha_register_player<Runtime>)
