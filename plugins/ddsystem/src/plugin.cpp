#include "formats.hpp"
#include "player.hpp"

using namespace ocha::runtime;
using Runtime = ddsystem::Runtime;

static bool inspectHeader(const u8 *h, u64 size, const char **outFmt, u32 *outCount) {
    auto rd32 = [](const u8 *p) -> u32 {
        return u32(p[0]) | (u32(p[1]) << 8) | (u32(p[2]) << 16) | (u32(p[3]) << 24);
    };
    if (size >= 0x20 && !memcmp(h, "DDP2", 4)) {
        u32 n = rd32(h + 4);
        if (n && n <= 200000 && 0x20ull + u64(n) * 0x10ull <= size) {
            *outFmt = "DDSystem DDP2";
            *outCount = n;
            return true;
        }
    }
    return false;
}

constexpr ModuleSpec spec{
    "ddsystem",
    "DDSystem",
    {
        ocha_create_detector(".hxb", "DDWu HXB", ocha_signature("DDWuHXB"), ocha_preview()),
        ocha_create_detector(".dat", ocha_signature("DDP2"), ocha_preview()),
        ocha_create_detector(".dat", ocha_signature("DDP3"), ocha_preview()),
    }};

int ddsystem::Runtime::index(ocha_session env) { return ocha_index_game(env, inspectHeader); }

OCHA_MODULE("ddsystem", OCHA_ENGINE, ocha_register_player<Runtime>)
