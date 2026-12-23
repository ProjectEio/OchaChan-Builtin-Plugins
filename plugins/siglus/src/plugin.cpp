#include "formats.hpp"
#include "player.hpp"

using Runtime = siglus::Runtime;

constexpr ModuleSpec spec{
    "siglus",
    "SiglusEngine",
    {
        ocha_create_detector("_menu.ss", "Siglus SS", ocha_companion("Gameexe.ini"),
                             ocha_min_size(4)),
        ocha_create_detector("Scene.pck", "Siglus scene", ocha_companion("Gameexe.dat"),
                             ocha_min_size(1), ocha_preview_as("Gameexe.dat")),
        ocha_create_detector("Scene.pck", "Siglus scene", ocha_companion("SiglusEngine.exe"),
                             ocha_min_size(1), ocha_preview_as("SiglusEngine.exe")),
    }};

OCHA_MODULE("siglus", OCHA_ENGINE, ocha_register_player<Runtime>)
