#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/Maika/ArcMIK01.cs (MIK01\x1a\0 archive layout).
inline bool mountMaikaMik01(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[16];
    if (fileSize < 14 || !readExactAt(f, 0, h, 14) || memcmp(h, "MIK01\x1a\0", 7))
        return false;
    unsigned count = le16(h + 8);
    u64 indexOff = le(h + 0x0a);
    if (!count || count > 65000 || indexOff + u64(count) * 0x10ull > fileSize)
        return false;
    vector<u8> table(static_cast<size_t>(count) * 0x10);
    if (!readExactAt(f, indexOff, table.data(), table.size()))
        return false;
    out.format = "MAIKA MIK01";
    out.entries.reserve(count);
    u64 dataOff = 0x0e;
    for (u32 i = 0; i < count; ++i) {
        const u8 *e = table.data() + size_t(i) * 0x10;
        u64 sz = le(e + 0x0c);
        if (dataOff + sz > indexOff)
            return false;
        out.entries.push_back({fixedString(e, 0x0c), dataOff, sz});
        dataOff += sz;
    }
    return true;
}
} // namespace ocha::pack
