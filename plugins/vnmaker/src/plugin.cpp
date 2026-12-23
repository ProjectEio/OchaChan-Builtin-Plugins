#include "web.hpp"
#include "formats.hpp"
#include "player.hpp"

using Runtime = vnmaker::Runtime;

constexpr ModuleSpec spec{"vnmaker", "Visual Novel Maker", {
    ocha_create_detector("data/SUMMARIES.json", "VN Maker project", ocha_companion("data/RESOURCES.json"),
                         ocha_contains("SUMMARIES"), ocha_preview()),
    ocha_create_detector("data/SUMMARIES.json.js", "VN Maker cache", ocha_companion("data/RESOURCES.json.js"),
                         ocha_contains("GS.dataCache"), ocha_preview()),
    ocha_create_detector("data/System.json", "VN Maker", ocha_companion("js/vnm.js"),
                         ocha_min_size(1), ocha_preview()),
    ocha_create_detector("resources/app/data/System.json", "VN Maker",
                         ocha_companion("resources/app/index.html"), ocha_min_size(1),
                         ocha_preview()),
}, webPages};

OCHA_MODULE("vnmaker", OCHA_ENGINE, ocha_register_player<Runtime>)
