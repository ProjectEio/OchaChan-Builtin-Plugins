#include "formats.hpp"
#include "player.hpp"

using Runtime = shsystem::Runtime;

constexpr ModuleSpec spec{"shsystem",
                          "SH System",
                          {
                              ocha_create_detector(".hst", ocha_signature("SHSysSC")),
                              ocha_create_detector(".hxp", ocha_signature("Him4"), ocha_preview()),
                              ocha_create_detector(".hxp", ocha_signature("Him5"), ocha_preview()),
                              ocha_create_detector(".hxp", ocha_signature("SHS6"), ocha_preview()),
                              ocha_create_detector(".hxp", ocha_signature("SHS7"), ocha_preview()),
                          }};

OCHA_MODULE("shsystem", OCHA_ENGINE, ocha_register_player<Runtime>)
