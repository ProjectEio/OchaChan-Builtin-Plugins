#include "formats.hpp"
#include "player.hpp"

constexpr ModuleSpec spec{
    "winters",
    "Winters",
    {
        ocha_create_detector("scr.ifp", ocha_signature("IAGS_IFP_01"), ocha_preview()),
        ocha_create_detector("script.dat", ocha_signature("CAPYBARA DAT 001"), ocha_preview()),
        ocha_create_detector(".ifp", ocha_signature("IAGS_IFP_01"), ocha_preview()),
    }};

using Runtime = winters::Runtime;
OCHA_MODULE("winters", OCHA_ENGINE, ocha_register_player<Runtime>)
