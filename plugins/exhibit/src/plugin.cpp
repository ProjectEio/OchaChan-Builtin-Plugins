#include "formats.hpp"
#include "player.hpp"

using Runtime = exhibit::Runtime;

constexpr ModuleSpec spec{
    "exhibit",
    "ExHIBIT",
    {
        ocha_create_detector(".rld", "ExHIBIT RLD", ocha_signature("\0DLR"), ocha_min_size(16)),
        ocha_create_detector(".gyu", "GYU", ocha_signature("GYU\032"), ocha_min_size(36),
                             ocha_preview()),
    }};

OCHA_MODULE("exhibit", OCHA_ENGINE, ocha_register_player<Runtime>)
