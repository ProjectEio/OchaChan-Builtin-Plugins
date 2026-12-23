#include "formats.hpp"
#include "player.hpp"

using Runtime = source_engine::Runtime;

constexpr ModuleSpec spec{
    "source",
    "Source Engine",
    {
        ocha_create_detector(".bsp", "Source VBSP", ocha_signature("VBSP"), ocha_preview()),
        ocha_create_detector(".vpk", "Source VPK", ocha_signature("4\022\252U"), ocha_preview()),
    }};

OCHA_MODULE("source", OCHA_ENGINE, ocha_register_player<Runtime>)
