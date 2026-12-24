#include "formats.hpp"
#include "player.hpp"

constexpr ModuleSpec spec{
    "xuse",
    "Xuse / ETERNAL",
    {
        ocha_create_detector(".cd3", "Xuse SMK", ocha_signature("SMK "), ocha_preview()),
        ocha_create_detector(".cd3", "Xuse NORI", ocha_signature("NORI"), ocha_preview()),
        ocha_create_detector("cdfiles.arc", ocha_signature("XARC"), ocha_preview()),
        ocha_create_detector("rio.arc", ocha_signature("MIKO"), ocha_preview()),
        ocha_create_detector("scenario/0000", "Xuse CD", ocha_min_size(20),
                             ocha_companion("scenario/0001"), ocha_preview()),
        ocha_create_detector(".cd", "Xuse CD", ocha_min_size(20), ocha_preview()),
        ocha_create_detector(".xarc", ocha_signature("XARC"), ocha_preview()),
        ocha_create_detector(".arc", ocha_signature("MIKO"), ocha_preview()),
        ocha_create_detector(".arc", ocha_signature("KOTORI"), ocha_preview()),
    }};

using Runtime = xuse::Runtime;
OCHA_MODULE("xuse", OCHA_ENGINE, ocha_register_player<Runtime>)
