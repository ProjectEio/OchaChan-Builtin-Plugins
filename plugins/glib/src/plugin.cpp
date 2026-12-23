#include "formats.hpp"
#include "player.hpp"

using Runtime = glib::Runtime;

constexpr ModuleSpec spec{
    "glib",
    "GLib",
    {
        ocha_create_detector(".bcs", "GLib BCS", ocha_signature("BCS\000"), ocha_preview()),
        ocha_create_detector(".g", ocha_signature("GML_ARC"), ocha_preview()),
    }};

OCHA_MODULE("glib", OCHA_ENGINE, ocha_register_player<Runtime>)
