#include "formats.hpp"
#include "player.hpp"

using Runtime = entis_gls::Runtime;

constexpr ModuleSpec spec{
    "entis_gls",
    "Entis GLS",
    {
        ocha_create_detector(".srcxml", "Entis GLS", ocha_contains("<xscript>")),
        ocha_create_detector(".srcxml", "Entis UTF16LE", ocha_signature("\xff\xfe")),
        ocha_create_detector(".srcxml", "Entis UTF16BE", ocha_signature("\xfe\xff")),
        ocha_create_detector(".noa", "Entis", ocha_signature("Entis\032"), ocha_preview()),
    }};

OCHA_MODULE("entis_gls", OCHA_ENGINE, ocha_register_player<Runtime>)
