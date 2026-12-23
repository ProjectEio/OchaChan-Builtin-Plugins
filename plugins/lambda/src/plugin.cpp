#include "archive_module.hpp"
#include "package.hpp"

constexpr ModuleSpec spec{
    "lambda",
    "Lambda",
    {
        ocha_create_detector(".dat", ocha_signature("CLS_FILELINK"), ocha_preview()),
    }};

using ocha::pack::mountLambdaCls;
OCHA_MODULE("lambda", OCHA_ENGINE, ocha_register_package<mountLambdaCls>)
