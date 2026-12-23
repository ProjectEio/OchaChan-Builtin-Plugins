#include "formats.hpp"
#include "player.hpp"

using Runtime = maika::Runtime;

constexpr ModuleSpec spec{
    "maika",
    "MAIKA",
    {
        ocha_create_detector(".adb", "MAIKA ADB", ocha_contains("KDKF"), ocha_preview()),
        ocha_create_detector(".dat", ocha_signature("MIK01"), ocha_preview()),
        ocha_create_detector(".dat", ocha_signature("MK2.0"), ocha_preview()),
        ocha_create_detector(".dat", ocha_signature("BL2.0"), ocha_preview()),
        ocha_create_detector(".dat", ocha_signature("SL1.0"), ocha_preview()),
        ocha_create_detector(".dat", ocha_signature("MP2.0"), ocha_preview()),
    }};

OCHA_MODULE("maika", OCHA_ENGINE, ocha_register_player<Runtime>)
