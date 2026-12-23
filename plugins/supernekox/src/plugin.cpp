#include "formats.hpp"
#include "player.hpp"

constexpr ModuleSpec spec{
    "supernekox",
    "Super NekoX",
    {
        ocha_create_detector("data/start_up.snx", "Super NekoX", ocha_contains("SNX"),
                             ocha_min_size(10), ocha_preview()),
        ocha_create_detector("start_up.snx", "Super NekoX", ocha_contains("SNX"), ocha_min_size(10),
                             ocha_preview()),
        ocha_create_detector(".gpc", ocha_signature("Gpc7"), ocha_min_size(8), ocha_preview()),
    }};
using Runtime = supernekox::Runtime;
OCHA_MODULE("supernekox", OCHA_ENGINE, ocha_register_player<Runtime>)
