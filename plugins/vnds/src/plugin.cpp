#include "script.hpp"
#include "story_plugin.hpp"

using Runtime = ocha::playback::StoryGame<ocha::playback::VNDS>;

constexpr ModuleSpec spec{"vnds", "VNDS", {
    ocha_create_detector("script/main.scr", "script", ocha_companion("info.txt"), ocha_min_size(1),
                         ocha_source(), ocha_preview()),
    ocha_create_detector("script/main.scr", "script", ocha_contains("bgload "), ocha_min_size(1),
                         ocha_source(), ocha_preview()),
}};

OCHA_MODULE("vnds", OCHA_ENGINE, ocha_register_player<Runtime>)
