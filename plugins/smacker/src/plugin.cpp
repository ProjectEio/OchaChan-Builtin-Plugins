#include "formats.hpp"

#include "player.hpp"

constexpr ModuleSpec spec{"smacker", "RAD Smacker", {
    ocha_create_detector(".smk", "Smacker Video", ocha_signature("SMK2"), ocha_preview()),
    ocha_create_detector(".smk", "Smacker Video", ocha_signature("SMK4"), ocha_preview()),
}};

OCHA_MODULE("smacker", OCHA_ENGINE, ocha_register_player<Runtime>)
