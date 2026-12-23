#include "formats.hpp"
#include "player.hpp"

constexpr ModuleSpec spec{"reallive", "RealLive", {
    ocha_create_detector("Seen.txt", "RealLive scenario", ocha_companion("Gameexe.ini"),
                         ocha_min_size(1), ocha_preview()),
    ocha_create_detector(".koe", ocha_signature("KOEPAC"), ocha_preview()),
}};

OCHA_MODULE("reallive", OCHA_ENGINE, ocha_register_player<reallive::Player>)
