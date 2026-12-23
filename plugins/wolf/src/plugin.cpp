#include "formats.hpp"
#include "player.hpp"

using Runtime = wolf::Runtime;

constexpr ModuleSpec spec{
    "wolf",
    "WOLF RPG Editor",
    {
        ocha_create_detector("Data/BasicData/Game.dat", "WOLF project",
                             ocha_companion("Data/BasicData/SysDatabase.dat"), ocha_min_size(1),
                             ocha_preview()),
        ocha_create_detector("Data.wolf", "WOLF data", ocha_companion("Game.exe"), ocha_min_size(1),
                             ocha_preview()),
    }};

OCHA_MODULE("wolf", OCHA_ENGINE, ocha_register_player<Runtime>)
