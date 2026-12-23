#include "formats.hpp"
#include "player.hpp"

using Runtime = pygame::Runtime;

constexpr ModuleSpec spec{
    "pygame",
    "Pygame",
    {
        ocha_create_detector("main.py", "Pygame", ocha_contains("import pygame")),
        ocha_create_detector("game.py", "Pygame", ocha_contains("import pygame")),
        ocha_create_detector(".py", "Pygame script", ocha_contains("pygame.display.set_mode")),
    },
    webPages};

OCHA_MODULE("pygame", OCHA_ENGINE, ocha_register_player<Runtime>)
