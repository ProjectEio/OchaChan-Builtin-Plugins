#include "formats.hpp"
#include "player.hpp"

using Runtime = ai5win::Runtime;

constexpr ModuleSpec spec{
    "ai5win",
    "AI5WIN",
    {
        ocha_create_detector("AI5WIN.INI", "AI5WIN MES", ocha_min_size(1)),
        ocha_create_detector("AI5ENG.INI", "AI5WIN MES", ocha_min_size(1)),
        ocha_create_detector("AI5WIN.exe", "AI5WIN ARC", ocha_companion("mes.arc"),
                             ocha_min_size(1), ocha_preview()),
    }};

OCHA_MODULE("ai5win", OCHA_ENGINE, ocha_register_player<Runtime>)
