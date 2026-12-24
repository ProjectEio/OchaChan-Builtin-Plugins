#include "formats.hpp"
#include "runtime.hpp"

constexpr ModuleSpec spec{
    "gem",
    "GEM / vnengine",
    {
        ocha_create_detector("scene.db6", ocha_signature("SQLite format 3"), ocha_preview()),
        ocha_create_detector("scene.db", ocha_signature("SQLite format 3"),
                             ocha_companion("system.db"), ocha_preview()),
        ocha_create_detector(".axr", ocha_signature("AXRe"), ocha_preview()),
        ocha_create_detector(".ax0", ocha_signature("AXRe"), ocha_preview()),
        ocha_create_detector(".ax1", ocha_signature("AXRe"), ocha_preview()),
        ocha_create_detector(".ax2", ocha_signature("AXRe"), ocha_preview()),
        ocha_create_detector(".ax3", ocha_signature("AXRe"), ocha_preview()),
        ocha_create_detector(".ax4", ocha_signature("AXRe"), ocha_preview()),
        ocha_create_detector(".ax5", ocha_signature("AXRe"), ocha_preview()),
        ocha_create_detector(".ax6", ocha_signature("AXRe"), ocha_preview()),
        ocha_create_detector(".ax7", ocha_signature("AXRe"), ocha_preview()),
        ocha_create_detector(".ax8", ocha_signature("AXRe"), ocha_preview()),
        ocha_create_detector(".ax9", ocha_signature("AXRe"), ocha_preview()),
        ocha_create_detector(".axa", ocha_signature("AXRe"), ocha_preview()),
        ocha_create_detector(".axb", ocha_signature("AXRe"), ocha_preview()),
        ocha_create_detector(".axc", ocha_signature("AXRe"), ocha_preview()),
        ocha_create_detector(".axd", ocha_signature("AXRe"), ocha_preview()),
        ocha_create_detector(".axe", ocha_signature("AXRe"), ocha_preview()),
        ocha_create_detector(".axf", ocha_signature("AXRe"), ocha_preview()),
    }};
using Runtime = gem::Runtime;
OCHA_MODULE("gem", OCHA_ENGINE, ocha_register_player<Runtime>)
