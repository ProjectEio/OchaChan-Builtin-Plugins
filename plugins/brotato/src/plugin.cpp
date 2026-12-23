#include "formats.hpp"
#include "player.hpp"

constexpr ModuleSpec spec{"brotato", "土豆兄弟", {
    ocha_create_detector("Brotato.pck", "Brotato PCK", ocha_signature(ocha::brotato::header),
                         ocha_preview()),
}};

OCHA_MODULE("brotato", OCHA_ENGINE, ocha_register_player<ocha::brotato::Player>)
