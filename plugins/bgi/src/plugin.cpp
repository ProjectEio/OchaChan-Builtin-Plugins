#include "script.hpp"
#include "story_plugin.hpp"

using namespace ocha::runtime;
using Runtime = ocha::playback::StoryGame<ocha::playback::Bgi>;

constexpr ModuleSpec spec{"bgi", "BGI / Ethornell", {
    ocha_create_detector(".arc", ocha_signature("BURIKO ARC20"), ocha_preview()),
    ocha_create_detector(".arc", ocha_signature("PackFile"), ocha_preview()),
}};

OCHA_MODULE("bgi", OCHA_ENGINE, ocha_register_player<Runtime>)
