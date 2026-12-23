#include "formats.hpp"
#include "player.hpp"

using Runtime = flash::Runtime;

constexpr ModuleSpec spec{"flash", "Adobe Flash (SWF)", {
    ocha_create_detector(".swf", "SWF FWS", ocha_signature("FWS"), ocha_preview()),
    ocha_create_detector(".swf", "SWF CWS", ocha_signature("CWS"), ocha_preview()),
    ocha_create_detector(".swf", "SWF ZWS", ocha_signature("ZWS"), ocha_preview()),
}, webPages};

OCHA_MODULE("flash", OCHA_ENGINE, ocha_register_player<Runtime>)
