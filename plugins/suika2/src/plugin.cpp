#include "script.hpp"
#include "story_plugin.hpp"

using Runtime = ocha::playback::StoryGame<ocha::playback::Suika2>;

constexpr ModuleSpec spec{"suika2", "Suika2", {
    ocha_create_detector("txt/init.txt", "script", ocha_companion("conf/config.txt"),
                         ocha_min_size(1), ocha_source()),
    ocha_create_detector("txt/init.txt", "script", ocha_contains("@bg "), ocha_min_size(1),
                         ocha_source()),
    ocha_create_detector("txt/init.txt", "script", ocha_contains("[bg "), ocha_min_size(1),
                         ocha_source()),
    ocha_create_detector("txt/init.txt", "script", ocha_contains("@ch "), ocha_min_size(1),
                         ocha_source()),
    ocha_create_detector("txt/init.txt", "script", ocha_contains("@bgm "), ocha_min_size(1),
                         ocha_source()),
    ocha_create_detector("txt/init.txt", "script", ocha_contains("@goto "), ocha_min_size(1),
                         ocha_source()),
    ocha_create_detector("conf/config.txt", "Suika2 config", ocha_companion("txt/init.txt"),
                         ocha_min_size(1)),
}};

OCHA_MODULE("suika2", OCHA_ENGINE, ocha_register_player<Runtime>)
