#include "formats.hpp"
#include "player.hpp"
constexpr ModuleSpec spec{
    "giga",
    "Giga / GXP",
    {
        ocha_create_detector("moacode.mwb", ocha_signature("ZMOA"), ocha_preview()),
        ocha_create_detector(".gxp", "GXP", ocha_signature("GXP\000"), ocha_preview()),
    }};
using Runtime = giga::Runtime;
OCHA_MODULE("giga", OCHA_ENGINE, ocha_register_player<Runtime>)
