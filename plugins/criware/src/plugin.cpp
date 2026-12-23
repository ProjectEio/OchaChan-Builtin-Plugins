#include "formats.hpp"
#include "runtime/io.hpp"

using namespace ocha::runtime;

static bool inspectHeader(const u8 *h, u64 size, const char **outFmt, u32 *outCount) {
    auto rd32 = [](const u8 *p) -> u32 {
        return u32(p[0]) | (u32(p[1]) << 8) | (u32(p[2]) << 16) | (u32(p[3]) << 24);
    };
    if (!memcmp(h, "AFS\0", 4)) {
        u32 n = rd32(h + 4);
        if (n && n <= 200000 && 8ull + u64(n) * 8ull <= size) {
            *outFmt = "CRI AFS";
            *outCount = n;
            return true;
        }
    }
    if (size >= 16 && !memcmp(h, "AFS2", 4)) {
        u32 n = rd32(h + 8);
        if (n && n <= 200000) {
            *outFmt = "CRI AFS2";
            *outCount = n;
            return true;
        }
    }
    return false;
}

#include "player.hpp"

constexpr ModuleSpec spec{"criware", "CRI Middleware", {
    ocha_create_detector(".cpk", "CPK", ocha_signature("CPK "), ocha_preview()),
    ocha_create_detector(".afs", "AFS", ocha_signature("AFS\000"), ocha_preview()),
    ocha_create_detector(".awb", ocha_signature("AFS2"), ocha_preview()),
    ocha_create_detector(".adx", "CRI ADX", ocha_signature("\200\000"), ocha_min_size(20)),
    ocha_create_detector(".hca", "CRI HCA", ocha_signature("HCA\000"), ocha_min_size(24)),
    ocha_create_detector(".usm", "CRI USM", ocha_signature("CRID"), ocha_min_size(40)),
}};

OCHA_MODULE("criware", OCHA_ENGINE, ocha_register_player<Runtime>)
