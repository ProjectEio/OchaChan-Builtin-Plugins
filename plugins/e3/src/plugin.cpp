#include "formats.hpp"
#include "runtime.hpp"

constexpr ModuleSpec spec{
    "e3",
    "Entertainment Executive Engine",
    {
        ocha_create_detector(".cab", ocha_signature("PackDat3"), ocha_preview()),
    }};

using Runtime = e3::Runtime;
OCHA_MODULE("e3", OCHA_ENGINE, ocha_register_player<Runtime>)
