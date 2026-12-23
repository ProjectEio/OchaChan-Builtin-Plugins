#include "formats.hpp"
#include "player.hpp"

constexpr ModuleSpec spec{"system4", "AliceSoft System 4", {
    ocha_create_detector("AliceStart.ini", "AliceStart", ocha_contains("CodeName"), ocha_preview()),
    ocha_create_detector(".ain", "AI2", ocha_signature("AI2\0"), ocha_preview()),
    ocha_create_detector(".ain", "AIN", ocha_signature("VERS"), ocha_preview()),
    ocha_create_detector(".afa", ocha_signature("AFAH"), ocha_preview()),
}};

OCHA_MODULE("system4", OCHA_ENGINE, ocha_register_player<system4::Player>)
