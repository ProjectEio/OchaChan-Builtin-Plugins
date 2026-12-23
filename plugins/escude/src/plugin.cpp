#include "formats.hpp"
#include "player.hpp"

using Runtime = escude::Runtime;

constexpr ModuleSpec spec{"escude", "Escu:de", {
    ocha_create_detector(".bin", ocha_signature("ESCR1_00"), ocha_preview()),
    ocha_create_detector(".bin", ocha_signature("ACPXPK01"), ocha_preview()),
    ocha_create_detector(".bin", ocha_signature("ACP_PK.1"), ocha_preview()),
    ocha_create_detector(".bin", ocha_signature("ESC-ARC"), ocha_preview()),
}};

OCHA_MODULE("escude", OCHA_ENGINE, ocha_register_player<Runtime>)
