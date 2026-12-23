#include "formats.hpp"
#include "player.hpp"

constexpr ModuleSpec spec{"system3", "AliceSoft System 3", {
    ocha_create_detector("ADISK.DAT", "AliceSoft DRI", ocha_min_size(768)),
    ocha_create_detector("ADISK.ALD", "AliceSoft ALD", ocha_companion("AGAME.ALD"), ocha_min_size(1),
                         ocha_preview()),
    ocha_create_detector(".ald", "AliceSoft ALD", ocha_min_size(528)),
}};

OCHA_MODULE("system3", OCHA_ENGINE, ocha_register_player<system3::Player>)
