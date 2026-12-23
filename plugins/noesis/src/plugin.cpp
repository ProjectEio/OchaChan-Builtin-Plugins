#include "formats.hpp"
#include "player.hpp"

using Runtime = noesis::Runtime;

constexpr ModuleSpec spec{
    "noesis",
    "Noesis",
    {
        ocha_create_detector("start.s", "IGScript", ocha_signature("\0\4\0")),
        ocha_create_detector("start.s", "IGScript", ocha_signature("\x0c\x08")),
        ocha_create_detector("start.s", "IGScript", ocha_signature("\x1c\x04")),
        ocha_create_detector("start.s", "IGScript", ocha_signature("\x04\x08")),
        ocha_create_detector("start.s", "IGScript", ocha_signature("\x0d\x08")),
        ocha_create_detector("start.s", "IGScript", ocha_signature("\x02\x04\0")),
        ocha_create_detector(".iga", ocha_signature("IGA0"), ocha_preview()),
    }};

OCHA_MODULE("noesis", OCHA_ENGINE, ocha_register_player<Runtime>)
