#include "formats.hpp"

#include "player.hpp"

constexpr ModuleSpec spec{"bink", "RAD Bink", {
    ocha_create_detector(".bik", "Bink Video", ocha_signature("BIK"), ocha_preview()),
}};

OCHA_MODULE("bink", OCHA_ENGINE, ocha_register_player<Runtime>)
