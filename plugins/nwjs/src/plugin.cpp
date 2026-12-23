#include "web.hpp"

constexpr ModuleSpec spec{"nwjs", "NW.js", {
    ocha_create_detector("package.json", "NW.js", ocha_contains("\"nw-builder\"")),
    ocha_create_detector("package.json", "NW.js", ocha_contains("\"nwjs\"")),
    ocha_create_detector("package.json", "NW.js", ocha_contains("\"nw\"")),
    ocha_create_detector("package.json", "NW.js", ocha_contains("\"node-webkit\"")),
    ocha_create_detector("package.json", "NW.js", ocha_companion("nw.dll"), ocha_min_size(1)),
}};

OCHA_MODULE("nwjs", OCHA_ENGINE, ocha_register_player<WebPlayer>)
