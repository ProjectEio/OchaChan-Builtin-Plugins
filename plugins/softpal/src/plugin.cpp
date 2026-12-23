#include "formats.hpp"
#include "player.hpp"

using Runtime = softpal::Runtime;

constexpr ModuleSpec spec{"softpal",
                          "Softpal",
                          {
                              ocha_create_detector("Script.src", ocha_signature("Sv20")),
                              ocha_create_detector(".052", ocha_signature("VAFS"), ocha_preview()),
                              ocha_create_detector(".055", ocha_signature("VAFS"), ocha_preview()),
                              ocha_create_detector(".056", ocha_signature("VAFS"), ocha_preview()),
                              ocha_create_detector(".058", ocha_signature("VAFS"), ocha_preview()),
                          }};

OCHA_MODULE("softpal", OCHA_ENGINE, ocha_register_player<Runtime>)
