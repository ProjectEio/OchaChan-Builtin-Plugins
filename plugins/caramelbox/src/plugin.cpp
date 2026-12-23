#include "archive_module.hpp"
#include "package.hpp"

constexpr ModuleSpec spec{"caramelbox",
                          "Caramel BOX",
                          {
                              ocha_create_detector(".bin", ocha_signature("ARC4"), ocha_preview()),
                              ocha_create_detector(".bin", ocha_signature("arc3"), ocha_preview()),
                          }};

using ocha::pack::mountCaramelHeader;
OCHA_MODULE("caramelbox", OCHA_ENGINE, ocha_register_header<mountCaramelHeader>)
