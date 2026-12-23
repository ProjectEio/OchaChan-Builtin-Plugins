#include "web.hpp"
#include "formats.hpp"
#include "player.hpp"

constexpr ModuleSpec spec{"godot", "Godot", {
    ocha_create_detector(".pck", "Godot PCK", ocha_signature("GDPC"), ocha_min_size(32),
                         ocha_preview()),
    ocha_create_detector("project.godot", "Godot project", ocha_contains("config_version=")),
}, webPages};

OCHA_MODULE("godot", OCHA_ENGINE, ocha_register_player<ocha::godot::Player>)
