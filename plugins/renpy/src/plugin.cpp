#include "web.hpp"
#include "script.hpp"
#include "story_plugin.hpp"

using Runtime = ocha::playback::StoryGame<ocha::playback::RenPy>;

constexpr ModuleSpec spec{"renpy", "Ren'Py", {
    ocha_create_detector("game/script.rpy", "script", ocha_contains("label start:"),
                         ocha_min_size(1), ocha_source(), ocha_preview()),
    ocha_create_detector("script.rpy", "script", ocha_contains("label start:"), ocha_min_size(1),
                         ocha_source(), ocha_preview()),
    ocha_create_detector(".rpy", "script", ocha_contains("label start:"), ocha_min_size(1),
                         ocha_source(), ocha_preview()),
    ocha_create_detector(".rpa", ocha_signature("RPA-3.2 "), ocha_preview()),
    ocha_create_detector(".rpa", ocha_signature("RPA-3.0 "), ocha_preview()),
    ocha_create_detector(".rpa", ocha_signature("RPA-2.0 "), ocha_preview()),
    ocha_create_detector(".rpyc", ocha_signature("RENPY RPC2"), ocha_preview()),
}, webPages};

OCHA_MODULE("renpy", OCHA_ENGINE, ocha_register_player<Runtime>)
