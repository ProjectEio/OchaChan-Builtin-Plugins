#include "formats.hpp"
#include "player.hpp"

using Runtime = film::Runtime;

constexpr ModuleSpec spec{
    "stack",
    "Stack",
    {
        ocha_create_detector(".ors", "FILMEngine ORS", ocha_contains("[PrintText]="),
                             ocha_preview()),
        ocha_create_detector(".ors", "FILMEngine ORS", ocha_signature("\xff\xfe"), ocha_preview()),
        ocha_create_detector(".gpk", "Stack PIDX", ocha_signature("STKFile0PIDX"),
                             ocha_contains("STKFile0PACKFILE"), ocha_min_size(33), ocha_tail(32)),
    }};

OCHA_MODULE("stack", OCHA_ENGINE, ocha_register_player<Runtime>)
