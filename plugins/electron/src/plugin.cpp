#include "web.hpp"

constexpr ModuleSpec spec{"electron", "Electron", {
    ocha_create_detector("package.json", "Electron", ocha_contains("\"electron\"")),
}};

OCHA_MODULE("electron", OCHA_ENGINE, ocha_register_player<WebPlayer>)
