#include "formats.hpp"
#include "player.hpp"

using Runtime = goldsrc::Runtime;

constexpr ModuleSpec spec{
    "goldsrc",
    "GoldSrc",
    {
        ocha_create_detector(".bsp", "GoldSrc BSP30", ocha_signature("\x1e\0\0\0"),
                             ocha_min_size(124), ocha_preview()),
        ocha_create_detector(".wad", "GoldSrc WAD", ocha_signature("WAD3"), ocha_preview()),
        ocha_create_detector(".wad", "GoldSrc WAD2", ocha_signature("WAD2"), ocha_preview()),
    }};

OCHA_MODULE("goldsrc", OCHA_ENGINE, ocha_register_player<Runtime>)
