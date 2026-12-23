#include "script.hpp"
#include "story_plugin.hpp"

using Runtime = ocha::playback::StoryGame<ocha::playback::ONScripter>;

constexpr ModuleSpec spec{"onscripter", "ONScripter", {
    ocha_create_detector("0.txt", "script", ocha_contains("*start"), ocha_min_size(1), ocha_source()),
    ocha_create_detector("00.txt", "script", ocha_contains("*start"), ocha_min_size(1),
                         ocha_source()),
}};

OCHA_MODULE("onscripter", OCHA_ENGINE, ocha_register_player<Runtime>)
