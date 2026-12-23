#include "web.hpp"
#include "formats.hpp"
#include "player.hpp"

using Runtime = cocos2d::Runtime;

constexpr ModuleSpec spec{"cocos2d", "Cocos2d / Creator", {
    ocha_create_detector(".cocos-project.json", "Cocos2d-x Lua", ocha_contains("project_type"),
                         ocha_companion("src/main.lua"), ocha_preview()),
    ocha_create_detector(".cocos-project.json", "Cocos2d-x", ocha_contains("engine_version"),
                         ocha_preview()),
    ocha_create_detector("project.json", "Cocos2d", ocha_contains("cocos2d")),
}, webPages};

OCHA_MODULE("cocos2d", OCHA_ENGINE, ocha_register_player<Runtime>)
