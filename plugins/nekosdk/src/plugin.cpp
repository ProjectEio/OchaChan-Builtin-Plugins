#include "formats.hpp"
#include "player.hpp"

using namespace ocha::runtime;
using Runtime = nekosdk::Runtime;

constexpr ModuleSpec spec{
    "nekosdk",
    "NekoSDK",
    {
        ocha_create_detector(".txt", "NekoSDK ADVSCRIPT2", ocha_signature("NEKOSDK_ADVSCRIPT2\0"),
                             ocha_min_size(19), ocha_preview()),
        ocha_create_detector(".pak", ocha_signature("NEKOPACK4A"), ocha_preview()),
        ocha_create_detector(".pak", ocha_signature("NEKOPACK4S"), ocha_preview()),
    }};

OCHA_MODULE("nekosdk", OCHA_ENGINE, ocha_register_player<Runtime>)
