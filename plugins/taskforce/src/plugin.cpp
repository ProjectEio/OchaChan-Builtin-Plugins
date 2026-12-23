#include "formats.hpp"
#include "runtime.hpp"

constexpr ModuleSpec spec{
    "taskforce",
    "Taskforce",
    {
        ocha_create_detector("taskforce.xml", "Taskforce", ocha_contains("<datafolder>"),
                             ocha_preview()),
        ocha_create_detector(".dat", ocha_signature("tskforce"), ocha_preview()),
    }};
using Runtime = taskforce::Runtime;
OCHA_MODULE("taskforce", OCHA_ENGINE, ocha_register_player<Runtime>)
