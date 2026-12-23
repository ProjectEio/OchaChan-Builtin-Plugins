#include "formats.hpp"
#include "player.hpp"

using Runtime = cryengine::Runtime;

constexpr ModuleSpec spec{
    "cryengine",
    "CryEngine",
    {
        ocha_create_detector("mission_mission0.xml", "CryEngine Mission",
                             ocha_contains("<Mission "), ocha_preview()),
        ocha_create_detector("game.cfg", "CryEngine cfg", ocha_contains("sys_game_folder")),
        ocha_create_detector("system.cfg", "CryEngine", ocha_companion("engine/engine.pak"),
                             ocha_min_size(1), ocha_preview()),
    }};

OCHA_MODULE("cryengine", OCHA_ENGINE, ocha_register_player<Runtime>)
