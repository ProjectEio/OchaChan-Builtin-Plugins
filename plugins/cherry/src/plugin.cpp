#include "formats.hpp"
#include "player.hpp"

constexpr ModuleSpec spec{
    "cherry",
    "Cherry",
    {
        ocha_create_detector(".scw", ocha_signature("SCW for GsWin3\0"), ocha_preview()),
        ocha_create_detector(".scw", ocha_signature("Scw5.x\0"), ocha_preview()),
        ocha_create_detector(".pak", ocha_signature("DataPack5\0"), ocha_preview()),
        ocha_create_detector(".pak", ocha_signature("CHERRY PACK 2.0"), ocha_preview()),
        ocha_create_detector(".pak", ocha_signature("CHERRY PACK 3.0"), ocha_preview()),
    }};

using Runtime = cherry::Runtime;
OCHA_MODULE("cherry", OCHA_ENGINE, ocha_register_player<Runtime>)
