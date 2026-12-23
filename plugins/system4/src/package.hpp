#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/AliceSoft/ArcAFA.cs (AFAH / AlicArch / INFO header).
inline bool mountAliceAfaHeader(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[44];
    if (fileSize < 44 || !readExactAt(f, 0, h, 44) || memcmp(h, "AFAH", 4))
        return false;
    if (!memcmp(h + 8, "AlicArch", 8) && !memcmp(h + 0x1c, "INFO", 4)) {
        u32 baseOff = le(h + 0x18);
        u32 packedSz = le(h + 0x20);
        u32 count = le(h + 0x28);
        if (!count || count > 200000 || baseOff > fileSize || 0x2cull + packedSz > fileSize)
            return false;
        out.format = "AliceSoft AFA";
        out.entries.push_back({"INFO", 0x2c, packedSz});
        return true;
    }
    if (le(h + 8) == 3) {
        u32 idxSz = le(h + 4);
        if (idxSz && 8ull + idxSz <= fileSize) {
            out.format = "AliceSoft AFA v3";
            out.entries.push_back({"INDEX", 8, idxSz});
            return true;
        }
    }
    return false;
}
} // namespace ocha::pack
