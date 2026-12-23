#include "web.hpp"
#include "script.hpp"
#include "story_plugin.hpp"

using Runtime = ocha::playback::StoryGame<ocha::playback::Narrat>;

constexpr ModuleSpec spec{"narrat", "Narrat", {
    ocha_create_detector(".narrat", "script", ocha_contains("main:"), ocha_min_size(1),
                         ocha_source(), ocha_preview()),
    ocha_create_detector("data/config.yaml", "Narrat project",
                         ocha_companion("data/dialogues.narrat"), ocha_min_size(1), ocha_preview()),
}, webPages};

OCHA_MODULE("narrat", OCHA_ENGINE, ocha_register_player<Runtime>)
