#include "formats.hpp"
#include "player.hpp"

using Runtime = ism::Runtime;
constexpr ModuleSpec spec{
    "ism",
    "ISM",
    {
        ocha_create_detector("system.ism", ocha_signature("ISM SCRIPT\0\0"), ocha_preview()),
        ocha_create_detector(".isa", ocha_signature("ISM ARCHIVED"), ocha_preview()),
    }};

OCHA_MODULE("ism", OCHA_ENGINE, ocha_register_player<Runtime>)
