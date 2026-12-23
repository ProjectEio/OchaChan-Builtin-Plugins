#include "formats.hpp"
#include "player.hpp"

using Runtime = malie::Runtime;

constexpr ModuleSpec spec{
    "malie",
    "Malie",
    {
        ocha_create_detector(".mls", "MalieScenario", ocha_signature("MalieScenario"),
                             ocha_preview()),
        ocha_create_detector(".lib", ocha_signature("LIBP"), ocha_preview()),
        ocha_create_detector(".lib", ocha_signature("LIBU"), ocha_preview()),
        ocha_create_detector(".mgf", ocha_signature("MalieGF"), ocha_preview()),
    }};

OCHA_MODULE("malie", OCHA_ENGINE, ocha_register_player<Runtime>)
