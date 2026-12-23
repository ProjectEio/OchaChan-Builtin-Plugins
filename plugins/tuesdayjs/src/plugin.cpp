#include "web.hpp"
#include "script.hpp"
#include "story_plugin.hpp"

using Runtime = ocha::playback::StoryGame<ocha::playback::TuesdayJS>;

constexpr ModuleSpec spec{"tuesdayjs", "Tuesday JS", {
    ocha_create_detector("story.json", "Tuesday JS", ocha_contains("\"parameters\""), ocha_source()),
    ocha_create_detector("tuesday.js", "Tuesday JS HTML", ocha_companion("index.html"),
                         ocha_min_size(1), ocha_preview()),
}, webPages};

OCHA_MODULE("tuesdayjs", OCHA_ENGINE, ocha_register_player<Runtime>)
