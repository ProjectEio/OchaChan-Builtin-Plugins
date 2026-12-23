#include "formats.hpp"
#include "web.hpp"

constexpr ModuleSpec spec{"unreal", "Unreal Engine", {
    ocha_create_detector(".uasset", "UE uasset", ocha_signature("\301\203*\236"), ocha_min_size(32),
                         ocha_preview()),
    ocha_create_detector(".utoc", "UE IoStore", ocha_signature("-==--==--==--==-"),
                         ocha_min_size(32), ocha_preview()),
}, webPages};

OCHA_MODULE("unreal", OCHA_ENGINE, ocha::web::registerIndex<ocha::web::unreal>)
