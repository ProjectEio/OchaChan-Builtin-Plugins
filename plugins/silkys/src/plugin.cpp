#include "formats.hpp"
#include "player.hpp"

using namespace ocha::runtime;
using Runtime = silkys::Runtime;

static bool inspectHeader(const u8 *h, u64 size, const char **outFmt, u32 *outCount) {
    auto rd32 = [](const u8 *p) -> u32 {
        return u32(p[0]) | (u32(p[1]) << 8) | (u32(p[2]) << 16) | (u32(p[3]) << 24);
    };
    if (size >= 16 && !memcmp(h, "GAMEDAT PAC", 11) && (h[11] == 'K' || h[11] == '2')) {
        u32 nameLen = h[11] == '2' ? 32u : 16u;
        u32 n = rd32(h + 12);
        if (n && n <= 200000 && 16ull + u64(n) * (nameLen + 8ull) <= size) {
            *outFmt = h[11] == '2' ? "GAMEDAT PAC2" : "GAMEDAT PACK";
            *outCount = n;
            return true;
        }
    }
    return false;
}

constexpr ModuleSpec spec{
    "silkys",
    "Silky's / GAMEDAT / PJADV",
    {
        ocha_create_detector(".mes", "Silky's Plus MES", ocha_contains("\x19"), ocha_min_size(20)),
        ocha_create_detector(".dat", ocha_signature("GAMEDAT PAC2"), ocha_preview()),
        ocha_create_detector(".dat", ocha_signature("PACK"), ocha_preview()),
    }};

int silkys::Runtime::archive(ocha_session env) { return ocha_index_game(env, inspectHeader); }

OCHA_MODULE("silkys", OCHA_ENGINE, ocha_register_player<Runtime>)
