#include "formats.hpp"
#include "runtime.hpp"

constexpr ModuleSpec spec{
    "djsystem",
    "DJSYSTEM",
    {
        ocha_create_detector(".dat", ocha_signature("FILECMB-DATA"), ocha_preview()),
    }};

using Runtime = djsystem::Runtime;
OCHA_MODULE("djsystem", OCHA_ENGINE, ocha_register_player<Runtime>)
