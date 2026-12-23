#include "script.hpp"
#include "story_plugin.hpp"

constexpr ModuleSpec spec{"lightvn", "Light.vn", {
    ocha_create_detector("Data/settings.xml", "Light.vn", ocha_contains("<settings"), ocha_source()),
    ocha_create_detector("settings.xml", "Light.vn", ocha_contains("<settings"), ocha_source()),
    ocha_create_detector("Data/Scripts/start0.txt", "Light.vn", ocha_contains("~"), ocha_source()),
    ocha_create_detector("Data/Scripts/start.txt", "Light.vn", ocha_contains("~"), ocha_source()),
}};

using Runtime = ocha::playback::StoryGame<ocha::playback::LightVN>;
OCHA_MODULE("lightvn", OCHA_ENGINE, ocha_register_player<Runtime>)
