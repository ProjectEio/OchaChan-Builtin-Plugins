#include "formats.hpp"
#include "runtime.hpp"

constexpr ModuleSpec spec{
    "lambda",
    "Lambda",
    {
        ocha_create_detector(".dat", ocha_signature("CLS_FILELINK"), ocha_preview()),
    }};

using Runtime = lambda_cls::Runtime;
OCHA_MODULE("lambda", OCHA_ENGINE, ocha_register_player<Runtime>)
