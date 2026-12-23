#include "web.hpp"
#include "formats.hpp"
#include "player.hpp"

constexpr ModuleSpec spec{"rpgmaker", "RPG Maker", {
    ocha_create_detector("RPG_RT.ldb", "RPG Maker 2000/2003", ocha_companion("RPG_RT.lmt"),
                         ocha_min_size(1), ocha_preview()),
    ocha_create_detector("js/rpg_core.js", "RPG Maker MV", ocha_companion("data/System.json"),
                         ocha_min_size(1), ocha_preview()),
    ocha_create_detector("js/rmmz_core.js", "RPG Maker MZ", ocha_companion("data/System.json"),
                         ocha_min_size(1), ocha_preview()),
    ocha_create_detector(".rgssad", "RGSSAD", ocha_signature("RGSSAD\000"), ocha_preview()),
    ocha_create_detector(".rgss2a", "RGSSAD", ocha_signature("RGSSAD\000"), ocha_preview()),
    ocha_create_detector(".rgss3a", "RGSSAD", ocha_signature("RGSSAD\000"), ocha_preview()),
    ocha_create_detector(".rvdata2", "Ruby Marshal", ocha_signature("\004\010"), ocha_preview()),
    ocha_create_detector(".rvdata", "Ruby Marshal", ocha_signature("\004\010"), ocha_preview()),
    ocha_create_detector(".rxdata", "Ruby Marshal", ocha_signature("\004\010"), ocha_preview()),
}, webPages};

OCHA_MODULE("rpgmaker", OCHA_ENGINE, ocha_register_player<Runtime>)
