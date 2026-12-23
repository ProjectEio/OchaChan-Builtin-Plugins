#include "web.hpp"
#include "script.hpp"
#include "story_plugin.hpp"

using Runtime = ocha::playback::StoryGame<ocha::playback::Ink>;

constexpr ModuleSpec spec{"ink", "Ink (inkle)", {
    ocha_create_detector(".json", "Ink compiled", ocha_contains("\"inkVersion\""), ocha_source()),
    ocha_create_detector(".ink", "Ink source", ocha_contains("==="), ocha_min_size(1),
                         ocha_source(), ocha_preview()),
}, webPages};

OCHA_MODULE("ink", OCHA_ENGINE, ocha_register_player<Runtime>)
