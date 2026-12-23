#include "formats.hpp"
#include "player.hpp"

constexpr ModuleSpec spec{
    "flyingshine",
    "Flying Shine PD",
    {
        ocha_create_detector("start.dsf", "Flying Shine DSF", ocha_companion("global.def"),
                             ocha_min_size(3), ocha_preview()),
        ocha_create_detector("start.dsf", "Flying Shine DSF", ocha_companion("player.def"),
                             ocha_min_size(3), ocha_preview()),
        ocha_create_detector(".pd", ocha_signature("PackOnly"), ocha_preview()),
        ocha_create_detector(".pd", ocha_signature("PackPlus"), ocha_preview()),
        ocha_create_detector(".pd", ocha_signature("FlyingShinePDFile"), ocha_min_size(17),
                             ocha_preview()),
    }};

using Runtime = flyingshine::Runtime;
OCHA_MODULE("flyingshine", OCHA_ENGINE, ocha_register_player<Runtime>)
