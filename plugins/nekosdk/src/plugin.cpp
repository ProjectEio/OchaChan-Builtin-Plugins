#include "formats.hpp"
#include "player.hpp"

using namespace ocha::runtime;
using Runtime = nekosdk::Runtime;

static bool inspectHeader(const u8 *h, u64 size, const char **outFmt, u32 *outCount) {
    auto rd32 = [](const u8 *p) -> u32 {
        return u32(p[0]) | (u32(p[1]) << 8) | (u32(p[2]) << 16) | (u32(p[3]) << 24);
    };
    if (size >= 16 && !memcmp(h, "NEKOPACK4", 9)) {
        u8 ver = h[9];
        u64 idxOff = ver == 'A' ? 0x0e : ver == 'S' ? 0x0a : 0;
        u64 idxLen = ver == 'A' ? rd32(h + 0x0a) : ver == 'S' ? u64(rd32(h + 0x0a)) + 12 : 0;
        if (idxOff && idxLen && idxOff + idxLen <= size) {
            *outFmt = ver == 'A' ? "NekoSDK NEKOPACK4A" : "NekoSDK NEKOPACK4S";
            *outCount = 1;
            return true;
        }
    }
    return false;
}

constexpr ModuleSpec spec{
    "nekosdk",
    "NekoSDK",
    {
        ocha_create_detector(".txt", "NekoSDK ADVSCRIPT2", ocha_signature("NEKOSDK_ADVSCRIPT2\0"),
                             ocha_min_size(19), ocha_preview()),
        ocha_create_detector(".pak", ocha_signature("NEKOPACK4A"), ocha_preview()),
        ocha_create_detector(".pak", ocha_signature("NEKOPACK4S"), ocha_preview()),
    }};

int nekosdk::Runtime::archive(ocha_session env) { return ocha_index_game(env, inspectHeader); }

OCHA_MODULE("nekosdk", OCHA_ENGINE, ocha_register_player<Runtime>)
