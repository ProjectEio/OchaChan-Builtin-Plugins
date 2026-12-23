#include "archive_module.hpp"
#include "package.hpp"

constexpr ModuleSpec spec{"gem",
                          "GEM / vnengine",
                          {
                              ocha_create_detector(".axr", ocha_signature("AXRe"), ocha_preview()),
                          }};

using ocha::pack::mountGemAxrHeader;
OCHA_MODULE("gem", OCHA_ENGINE, ocha_register_header<mountGemAxrHeader>)
