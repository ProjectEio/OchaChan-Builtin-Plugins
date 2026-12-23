#include "script.hpp"
#include "story_plugin.hpp"

using Runtime = ocha::playback::StoryGame<ocha::playback::NScripter>;

constexpr ModuleSpec spec{"nscripter", "NScripter", {
    ocha_create_detector("nscr_sec.dat", "script", ocha_contains("*start"), ocha_min_size(1),
                         ocha_source(), ocha_preview()),
    ocha_create_detector("nscript.dat", "NScripter NSA", ocha_companion("arc.nsa"), ocha_min_size(1),
                         ocha_preview()),
    ocha_create_detector("0.txt", "script", ocha_contains("*start"), ocha_companion("nscr.exe"),
                         ocha_min_size(1), ocha_source()),
    ocha_create_detector("00.txt", "script", ocha_contains("*start"), ocha_companion("nscr.exe"),
                         ocha_min_size(1), ocha_source()),
}};

OCHA_MODULE("nscripter", OCHA_ENGINE, ocha_register_player<Runtime>)
