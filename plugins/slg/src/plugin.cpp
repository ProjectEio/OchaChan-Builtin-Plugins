#include "formats.hpp"
#include "player.hpp"

using Runtime = slg::Runtime;

constexpr ModuleSpec spec{
    "slg",
    "SLG System",
    {
        ocha_create_detector("main.sd", "SLG System SD", ocha_companion("main.sfn"),
                             ocha_min_size(5)),
        ocha_create_detector(".szs", ocha_signature("SZS100__"), ocha_preview()),
    }};

OCHA_MODULE("slg", OCHA_ENGINE, ocha_register_player<Runtime>)
