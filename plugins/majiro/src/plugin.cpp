#include "formats.hpp"
#include "game.hpp"

constexpr ModuleSpec spec{"majiro", "Majiro", {
    ocha_create_detector(".arc", ocha_signature("MajiroArcV1.000\0"), ocha_min_size(28),
                         ocha_preview()),
    ocha_create_detector(".arc", ocha_signature("MajiroArcV2.000\0"), ocha_min_size(28),
                         ocha_preview()),
    ocha_create_detector(".arc", ocha_signature("MajiroArcV3.000\0"), ocha_min_size(28),
                         ocha_preview()),
    ocha_create_detector(".mjo", ocha_signature("MajiroObjV1.000\0"), ocha_min_size(32),
                         ocha_preview()),
    ocha_create_detector(".mjo", ocha_signature("MajiroObjX1.000\0"), ocha_min_size(32),
                         ocha_preview()),
    ocha_create_detector(".mjo", ocha_signature("MjPlainBytecode\0"), ocha_min_size(32),
                         ocha_preview()),
}};

OCHA_MODULE("majiro", OCHA_ENGINE, ocha_register_player<ocha::majiro::Game>)
