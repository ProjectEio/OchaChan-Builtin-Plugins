#include "formats.hpp"
#include "player.hpp"

using Runtime = emon::Runtime;

constexpr ModuleSpec spec{
    "emon",
    "Emon Engine",
    {
        ocha_create_detector("asmainscript.txt", "Emon Script", ocha_contains("#Start"),
                             ocha_preview()),
        ocha_create_detector(".txt", "Emon Script", ocha_signature("#Start"),
                             ocha_contains("#SceneName("), ocha_preview()),
        ocha_create_detector(".eme", ocha_signature("RREDATA"), ocha_preview()),
        ocha_create_detector(".rre", ocha_signature("RREDATA"), ocha_preview()),
    }};

OCHA_MODULE("emon", OCHA_ENGINE, ocha_register_player<Runtime>)
