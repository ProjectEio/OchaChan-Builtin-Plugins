#include "script.hpp"
#include "story_plugin.hpp"

using Runtime = ocha::playback::StoryGame<ocha::playback::KiriKiri>;

constexpr ModuleSpec spec{"kirikiri", "KiriKiri / KAG", {
    ocha_create_detector("data/scenario/first.ks", "script", ocha_companion("data/startup.tjs"),
                         ocha_min_size(1), ocha_source(), ocha_preview_as("startup.tjs")),
    ocha_create_detector("scenario/first.ks", "script", ocha_companion("startup.tjs"),
                         ocha_min_size(1), ocha_source(), ocha_preview_as("startup.tjs")),
    ocha_create_detector(".xp3", "XP3", ocha_signature("XP3\015\012 \012\032\213g\001"),
                         ocha_min_size(19), ocha_preview()),
}};

OCHA_MODULE("kirikiri", OCHA_ENGINE, ocha_register_player<Runtime>)
