#include "formats.hpp"
#include "player.hpp"

using Runtime = cmvs::Runtime;

constexpr ModuleSpec spec{
    "cmvs",
    "CMVS / CVNS",
    {
        ocha_create_detector(".ps3", "CMVS PS2A", ocha_signature("PS2A"), ocha_preview()),
        ocha_create_detector(".cpz", ocha_signature("CPZ1"), ocha_preview()),
        ocha_create_detector(".cpz", ocha_signature("CPZ2"), ocha_preview()),
        ocha_create_detector(".cpz", ocha_signature("CPZ5"), ocha_preview()),
        ocha_create_detector(".cpz", ocha_signature("CPZ6"), ocha_preview()),
        ocha_create_detector(".cpz", ocha_signature("CPZ7"), ocha_preview()),
    }};

OCHA_MODULE("cmvs", OCHA_ENGINE, ocha_register_player<Runtime>)
