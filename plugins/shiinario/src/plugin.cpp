#include "formats.hpp"
#include "player.hpp"

using namespace ocha::runtime;
using Runtime = shiinario::Runtime;

static bool inspectHeader(const u8 *h, u64 size, const char **outFmt, u32 *outCount) {
    auto rd32 = [](const u8 *p) -> u32 {
        return u32(p[0]) | (u32(p[1]) << 8) | (u32(p[2]) << 16) | (u32(p[3]) << 24);
    };
    if (size >= 16 && !memcmp(h, "WARC 1.", 7)) {
        u32 idxOff = 0xf182ad82u ^ rd32(h + 8);
        if (idxOff && idxOff < size) {
            *outFmt = "Shiina Rio WARC";
            *outCount = 1;
            return true;
        }
    }
    return false;
}

constexpr ModuleSpec spec{
    "shiinario",
    "Shiina Rio",
    {
        ocha_create_detector(".txt", "ShiinaRio TXT", ocha_contains("$L_BG,"), ocha_preview()),
        ocha_create_detector(".txt", "ShiinaRio TXT", ocha_contains("$L_CHR,"), ocha_preview()),
        ocha_create_detector(".txt", "ShiinaRio TXT", ocha_contains("$EX,10,2,"), ocha_preview()),
        ocha_create_detector(".txt", "ShiinaRio TXT", ocha_contains("$CJUMP,_D"), ocha_preview()),
        ocha_create_detector(".war", ocha_signature("WARC 1.7"), ocha_preview()),
        ocha_create_detector(".war", ocha_signature("WARC 1.6"), ocha_preview()),
        ocha_create_detector(".war", ocha_signature("WARC 1.5"), ocha_preview()),
        ocha_create_detector(".war", ocha_signature("WARC 1.4"), ocha_preview()),
        ocha_create_detector(".war", ocha_signature("WARC 1.3"), ocha_preview()),
        ocha_create_detector(".war", ocha_signature("WARC 1.2"), ocha_preview()),
        ocha_create_detector(".war", ocha_signature("WARC 1.1"), ocha_preview()),
    }};

int shiinario::Runtime::index(ocha_session env) { return ocha_index_game(env, inspectHeader); }

OCHA_MODULE("shiinario", OCHA_ENGINE, ocha_register_player<Runtime>)
