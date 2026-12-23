#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/DDSystem/ArcDDP.cs (DDP2 archive layout).
inline bool mountDdSystemDdp2(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[0x20];
    if (fileSize < 0x20 || !readExactAt(f, 0, h, sizeof(h)) || memcmp(h, "DDP2", 4))
        return false;
    u32 count = le(h + 4);
    if (!count || count > 200000 || 0x20ull + u64(count) * 0x10ull > fileSize)
        return false;
    vector<u8> table(static_cast<size_t>(count) * 0x10);
    if (!readExactAt(f, 0x20, table.data(), table.size()))
        return false;
    out.format = "DDSystem DDP2";
    out.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        const u8 *e = table.data() + size_t(i) * 0x10;
        u64 off = le(e);
        u64 unpacked = le(e + 4);
        u64 packed = le(e + 8);
        u64 sz = packed ? packed : unpacked;
        if (off < 0x20ull + u64(count) * 0x10ull || off + sz > fileSize)
            return false;
        out.entries.push_back({"entry_" + to_string(i), off, sz});
    }
    return true;
}
} // namespace ocha::pack
