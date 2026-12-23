#include "formats.hpp"
#include "runtime/io.hpp"

using namespace ocha::runtime;

static bool inspectHeader(const u8 *h, u64 size, const char **outFmt, u32 *outCount) {
    auto rd32 = [](const u8 *p) -> u32 {
        return u32(p[0]) | (u32(p[1]) << 8) | (u32(p[2]) << 16) | (u32(p[3]) << 24);
    };
    if (size >= 16 && !memcmp(h, "YPF\0", 4)) {
        u32 n = rd32(h + 8), dirSz = rd32(h + 12);
        if (n && n <= 200000 && dirSz >= u64(n) * 0x17ull && 0x20ull + dirSz <= size) {
            *outFmt = "YU-RIS YPF";
            *outCount = n;
            return true;
        }
    }
    return false;
}

#include "player.hpp"
using Runtime = yuris::Runtime;

constexpr ModuleSpec spec{
    "yuris",
    "YU-RIS",
    {
        ocha_create_detector("ysc.ybn", ocha_signature("YSCM")),
        ocha_create_detector(".ypf", "YPF", ocha_signature("YPF\000"), ocha_preview()),
    }};

OCHA_MODULE("yuris", OCHA_ENGINE, ocha_register_player<Runtime>)
