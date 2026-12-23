#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Valve GoldSrc / id Tech WAD2 / WAD3 full lump directory parser.
inline bool mountGoldSrcWad(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[12];
    if (fileSize < 12 || !readExactAt(f, 0, h, 12))
        return false;
    if (memcmp(h, "WAD2", 4) && memcmp(h, "WAD3", 4))
        return false;
    u32 count = le(h + 4);
    u64 dirOff = le(h + 8);
    if (!count || count > 200000 || dirOff + u64(count) * 32ull > fileSize)
        return false;
    vector<u8> table(static_cast<size_t>(count) * 32);
    if (!readExactAt(f, dirOff, table.data(), table.size()))
        return false;
    out.format = h[3] == '3' ? "GoldSrc WAD3" : "id WAD2";
    out.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        const u8 *e = table.data() + size_t(i) * 32;
        u64 pos = le(e);
        u64 diskSz = le(e + 4);
        if (pos + diskSz > fileSize)
            return false;
        out.entries.push_back({fixedString(e + 16, 16), pos, diskSz});
    }
    return true;
}
} // namespace ocha::pack
