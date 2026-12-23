#include "formats.hpp"
#include "player.hpp"

using Runtime = nitroplus::Runtime;

constexpr ModuleSpec spec{
    "nitroplus",
    "Nitroplus",
    {
        ocha_create_detector("boot.nss", "Nitroplus NSS", ocha_contains("chapter main")),
        ocha_create_detector(".npk", ocha_signature("NPK2"), ocha_preview()),
        ocha_create_detector(".npa", "NPA", ocha_signature("NPA\001"), ocha_preview()),
    }};

OCHA_MODULE("nitroplus", OCHA_ENGINE, ocha_register_player<Runtime>)
