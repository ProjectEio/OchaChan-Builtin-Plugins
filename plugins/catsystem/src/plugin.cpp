#include "script.hpp"
#include "story_plugin.hpp"

using namespace ocha::runtime;
using Runtime = ocha::playback::StoryGame<ocha::playback::CatSystem>;

constexpr ModuleSpec spec{"catsystem", "CatSystem2", {
    ocha_create_detector(".cst", ocha_signature("CatScene"), ocha_preview()),
    ocha_create_detector(".int", "KIF", ocha_signature("KIF\000"), ocha_preview()),
}};

OCHA_MODULE("catsystem", OCHA_ENGINE, ocha_register_player<Runtime>)
