#include "script.hpp"
#include "story_plugin.hpp"

using Runtime = ocha::playback::StoryGame<ocha::playback::Naninovel>;

constexpr ModuleSpec spec{"naninovel", "Naninovel (Unity)", {
    ocha_create_detector(".nani", "script", ocha_contains("@back "), ocha_min_size(1), ocha_source(),
                         ocha_preview()),
    ocha_create_detector(".nani", "script", ocha_contains("@char "), ocha_min_size(1), ocha_source(),
                         ocha_preview()),
    ocha_create_detector(".nani", "script", ocha_contains("@goto "), ocha_min_size(1), ocha_source(),
                         ocha_preview()),
    ocha_create_detector(".nani", "script", ocha_contains("@stop"), ocha_min_size(1), ocha_source(),
                         ocha_preview()),
}};

OCHA_MODULE("naninovel", OCHA_ENGINE, ocha_register_player<Runtime>)
