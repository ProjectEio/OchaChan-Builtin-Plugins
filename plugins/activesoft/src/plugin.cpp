#include "formats.hpp"
#include "player.hpp"

constexpr ModuleSpec spec{
    "activesoft",
    "ActiveSoft",
    {
        ocha_create_detector("start.hgo", "A98SYS HGO", ocha_min_size(42), ocha_preview()),
        ocha_create_detector("a98sys.pak", "A98SYS", ocha_min_size(34), ocha_preview()),
        ocha_create_detector(".pak", ocha_signature("ADPACK32"), ocha_preview()),
        ocha_create_detector(".pak", ocha_signature("ADPACK"), ocha_preview()),
    }};

using Runtime = activesoft::Runtime;
OCHA_MODULE("activesoft", OCHA_ENGINE, ocha_register_player<Runtime>)
