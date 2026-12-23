#include "formats.hpp"
#include "player.hpp"

using Runtime = digitalworks::Runtime;

constexpr ModuleSpec spec{
    "digitalworks",
    "Digital Works",
    {
        ocha_create_detector("tak.bin", "Digital Works TAK", ocha_signature("\xa8\0"),
                             ocha_preview()),
        ocha_create_detector("tak.bin", "Digital Works TAK", ocha_signature("\xaa\0"),
                             ocha_preview()),
        ocha_create_detector("tak.bin", "Digital Works TAK", ocha_signature("\xa1\x33\0\0"),
                             ocha_preview()),
        ocha_create_detector(".pac", ocha_signature("PPAC-PAC"), ocha_preview()),
    }};

OCHA_MODULE("digitalworks", OCHA_ENGINE, ocha_register_player<Runtime>)
