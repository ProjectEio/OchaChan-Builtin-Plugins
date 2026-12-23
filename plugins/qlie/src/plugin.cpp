#include "formats.hpp"
#include "player.hpp"

using Runtime = qlie::Runtime;

constexpr ModuleSpec spec{"qlie",
                          "QLIE",
                          {
                              ocha_create_detector("root.s", "QLIE AVG", ocha_contains("@@top")),
                              ocha_create_detector("start.s", "QLIE AVG", ocha_contains("@@top")),
                              ocha_create_detector(".pack", ocha_signature("FilePackVer3.1"),
                                                   ocha_min_size(32), ocha_tail(28)),
                              ocha_create_detector(".pack", ocha_signature("FilePackVer3.0"),
                                                   ocha_min_size(32), ocha_tail(28)),
                              ocha_create_detector(".pack", ocha_signature("FilePackVer2.0"),
                                                   ocha_min_size(32), ocha_tail(28)),
                              ocha_create_detector(".pack", ocha_signature("FilePackVer1.0"),
                                                   ocha_min_size(32), ocha_tail(28)),
                          }};

OCHA_MODULE("qlie", OCHA_ENGINE, ocha_register_player<Runtime>)
