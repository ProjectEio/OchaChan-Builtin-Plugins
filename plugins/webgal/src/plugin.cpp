#include "web.hpp"
#include "script.hpp"
#include "story_plugin.hpp"

using Runtime = ocha::playback::StoryGame<ocha::playback::WebGAL>;

constexpr ModuleSpec spec{"webgal", "WebGAL", {
    ocha_create_detector("game/scene/start.txt", "script", ocha_companion("game/config.txt"),
                         ocha_min_size(1), ocha_source()),
    ocha_create_detector("game/scene/start.txt", "script", ocha_companion("config.txt"),
                         ocha_min_size(1), ocha_source()),
    ocha_create_detector("game/scene/start.txt", "script", ocha_contains("changeBg:"),
                         ocha_min_size(1), ocha_source()),
    ocha_create_detector("game/scene/start.txt", "script", ocha_contains("changeFigure:"),
                         ocha_min_size(1), ocha_source()),
    ocha_create_detector("game/scene/start.txt", "script", ocha_contains("changeScene:"),
                         ocha_min_size(1), ocha_source()),
    ocha_create_detector("game/scene/start.txt", "script", ocha_contains("intro:"), ocha_min_size(1),
                         ocha_source()),
    ocha_create_detector("game/scene/start.txt", "script", ocha_contains("choose:"),
                         ocha_min_size(1), ocha_source()),
    ocha_create_detector("game/scene/start.txt", "script", ocha_contains("bgm:"), ocha_min_size(1),
                         ocha_source()),
    ocha_create_detector("config.txt", "WebGAL config", ocha_companion("game/scene/start.txt"),
                         ocha_min_size(1)),
}, webPages};

OCHA_MODULE("webgal", OCHA_ENGINE, ocha_register_player<Runtime>)
