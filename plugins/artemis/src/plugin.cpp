#include "script.hpp"
#include "story_plugin.hpp"

using namespace ocha::runtime;
using Runtime = ocha::playback::StoryGame<ocha::playback::Artemis>;

constexpr ModuleSpec spec{"artemis", "Artemis", {
    ocha_create_detector(".ast", "script", ocha_contains("block_"), ocha_min_size(1), ocha_source(),
                         ocha_preview()),
    ocha_create_detector(".pfs", ocha_signature("pf8"), ocha_preview()),
    ocha_create_detector(".pfs", ocha_signature("pf6"), ocha_preview()),
    ocha_create_detector(".pfs", ocha_signature("pf2"), ocha_preview()),
}};

OCHA_MODULE("artemis", OCHA_ENGINE, ocha_register_player<Runtime>)
