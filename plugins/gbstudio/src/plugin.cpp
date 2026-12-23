#include "web.hpp"
#include "formats.hpp"
#include "player.hpp"

constexpr ModuleSpec spec{"gbstudio", "GB Studio", {
    ocha_create_detector(".gb", "Game Boy", ocha_min_size(32768), ocha_preview()),
    ocha_create_detector(".gbsproj", "GB Studio", ocha_contains("\"_resourceType\""), ocha_preview()),
}, webPages};

OCHA_MODULE("gbstudio", OCHA_ENGINE, ocha_register_player<ocha::gb::Player>)
