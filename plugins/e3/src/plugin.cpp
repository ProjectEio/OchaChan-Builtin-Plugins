#include "archive_module.hpp"
#include "package.hpp"

constexpr ModuleSpec spec{
    "e3",
    "Entertainment Executive Engine",
    {
        ocha_create_detector(".cab", ocha_signature("PackDat3"), ocha_preview()),
    }};

using ocha::pack::mountE3PackDat;
OCHA_MODULE("e3", OCHA_ENGINE, ocha_register_package<mountE3PackDat>)
