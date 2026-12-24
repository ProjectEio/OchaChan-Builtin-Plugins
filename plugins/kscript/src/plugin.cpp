#include "formats.hpp"
#include "runtime.hpp"
constexpr ModuleSpec spec{
    "kscript",
    "KScript",
    {
        ocha_create_detector(".kpc", ocha_signature("SCRPACK1"), ocha_preview()),
    }};
using Runtime = kscript::Runtime;
OCHA_MODULE("kscript", OCHA_ENGINE, ocha_register_player<Runtime>)
