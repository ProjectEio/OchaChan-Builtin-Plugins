#include "formats.hpp"
#include "player.hpp"

using Runtime = livemaker::Runtime;

constexpr ModuleSpec spec{
    "livemaker",
    "LiveMaker",
    {
        ocha_create_detector("gamemain.lsb", "LiveMaker LSB", ocha_min_size(17), ocha_preview()),
        ocha_create_detector("game.dat", ocha_signature("vff"), ocha_preview()),
    }};

OCHA_MODULE("livemaker", OCHA_ENGINE, ocha_register_player<Runtime>)
