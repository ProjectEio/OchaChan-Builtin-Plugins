#include "web.hpp"
#include "script.hpp"
#include "story_plugin.hpp"

using Runtime = ocha::playback::StoryGame<ocha::playback::Tyrano>;

constexpr ModuleSpec spec{"tyrano", "TyranoScript", {
    ocha_create_detector("data/scenario/first.ks", "script", ocha_companion("tyrano/tyrano.js"),
                         ocha_min_size(1), ocha_source(), ocha_preview_as("tyrano.js")),
    ocha_create_detector("data/scenario/first.ks", "script",
                         ocha_companion("data/system/Config.tjs"), ocha_min_size(1), ocha_source()),
    ocha_create_detector("tyrano/tyrano.js", "Tyrano HTML", ocha_companion("index.html"),
                         ocha_min_size(1), ocha_preview()),
}, webPages};

OCHA_MODULE("tyrano", OCHA_ENGINE, ocha_register_player<Runtime>)
