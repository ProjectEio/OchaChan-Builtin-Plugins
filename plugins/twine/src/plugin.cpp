#include "web.hpp"
#include "script.hpp"
#include "story_plugin.hpp"

using Runtime = ocha::playback::StoryGame<ocha::playback::Twine>;

constexpr ModuleSpec spec{"twine", "Twine", {
    ocha_create_detector(".html", "Twine", ocha_contains("<tw-storydata"), ocha_min_size(32),
                         ocha_source()),
    ocha_create_detector(".htm", "Twine", ocha_contains("<tw-storydata"), ocha_min_size(32),
                         ocha_source()),
}, webPages};

OCHA_MODULE("twine", OCHA_ENGINE, ocha_register_player<Runtime>)
