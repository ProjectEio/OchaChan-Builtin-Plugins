#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/Pajamas/ArcGameDat.cs (GAMEDAT PACK / GAMEDAT PAC2).
inline bool mountSilkysGameDat(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[16];
    if (fileSize < 16 || !readExactAt(f, 0, h, 16) || memcmp(h, "GAMEDAT PAC", 11))
        return false;
    u8 verByte = h[11];
    u32 nameLen = verByte == 'K' ? 16u : verByte == '2' ? 32u : 0u;
    if (!nameLen)
        return false;
    u32 count = le(h + 12);
    if (!count || count > 200000)
        return false;
    u64 namesOff = 16;
    u64 idxOff = namesOff + u64(nameLen) * count;
    u64 baseOff = idxOff + 8ull * count;
    if (baseOff > fileSize)
        return false;
    vector<u8> table(static_cast<size_t>(baseOff - namesOff));
    if (!readExactAt(f, namesOff, table.data(), table.size()))
        return false;
    out.format = verByte == '2' ? "GAMEDAT PAC2" : "GAMEDAT PACK";
    out.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        const u8 *nm = table.data() + size_t(i) * nameLen;
        const u8 *meta = table.data() + size_t(nameLen) * count + size_t(i) * 8;
        u64 off = baseOff + le(meta);
        u64 sz = le(meta + 4);
        if (off + sz > fileSize)
            return false;
        out.entries.push_back({fixedString(nm, nameLen), off, sz});
    }
    return true;
}
} // namespace ocha::pack
