#include "formats.hpp"
#include "runtime.hpp"

constexpr ModuleSpec spec{"den",
                          "DenSDK",
                          {
                              ocha_create_detector(".dat", ocha_signature("DAF1"), ocha_preview()),
                              ocha_create_detector(".dat", ocha_signature("DAF2"), ocha_preview()),
                          }};

using Runtime = den::Runtime;
OCHA_MODULE("den", OCHA_ENGINE, ocha_register_player<Runtime>)
