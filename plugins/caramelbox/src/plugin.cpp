#include "formats.hpp"
#include "runtime.hpp"

constexpr ModuleSpec spec{"caramelbox",
                          "Caramel BOX",
                          {
                              ocha_create_detector(".bin", ocha_signature("ARC4"), ocha_preview()),
                              ocha_create_detector(".dat", ocha_signature("ARC4"), ocha_preview()),
                              ocha_create_detector(".bin", ocha_signature("arc3"), ocha_preview()),
                              ocha_create_detector(".ar3", ocha_signature("arc3"), ocha_preview()),
                              ocha_create_detector(".ac3", ocha_signature("arc3"), ocha_preview()),
                          }};
using Runtime = caramel::Runtime;
OCHA_MODULE("caramelbox", OCHA_ENGINE, ocha_register_player<Runtime>)
