#include "archive_module.hpp"
#include "package.hpp"

constexpr ModuleSpec spec{"den",
                          "DenSDK",
                          {
                              ocha_create_detector(".dat", ocha_signature("DAF1"), ocha_preview()),
                              ocha_create_detector(".dat", ocha_signature("DAF2"), ocha_preview()),
                          }};

using ocha::pack::mountDen;
OCHA_MODULE("den", OCHA_ENGINE, ocha_register_package<mountDen>)
