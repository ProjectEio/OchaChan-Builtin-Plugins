#include "formats.hpp"
#include "player.hpp"

using Runtime = ai6win::Runtime;

constexpr ModuleSpec spec{
    "ai6win",
    "AI6WIN",
    {
        ocha_create_detector("AI6Win.ini", "AI6WIN MES", ocha_min_size(1)),
        ocha_create_detector("data.arc", "AI6WIN ARC", ocha_companion("mes.arc"), ocha_min_size(1),
                             ocha_preview()),
    }};

OCHA_MODULE("ai6win", OCHA_ENGINE, ocha_register_player<Runtime>)
