#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/Slg/ArcSZS.cs (SZS100__ archive layout).
inline bool mountSlgSzs(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[16];
    if (fileSize < 16 || !readExactAt(f, 0, h, 16) || memcmp(h, "SZS100__", 8))
        return false;
    u32 count = le(h + 0x0c);
    u64 tableBytes = u64(count) * 0x110ull;
    if (!count || count > 200000 || 0x10ull + tableBytes > fileSize)
        return false;
    vector<u8> table(static_cast<size_t>(tableBytes));
    if (!readExactAt(f, 0x10, table.data(), table.size()))
        return false;
    out.format = "SLG SZS100";
    out.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        const u8 *e = table.data() + size_t(i) * 0x110;
        u64 off = le64(e + 0x100);
        u64 sz = le(e + 0x108);
        if (off < 0x10ull + tableBytes || off + sz > fileSize)
            return false;
        out.entries.push_back({fixedString(e, 0x100), off, sz});
    }
    return true;
}
} // namespace ocha::pack
