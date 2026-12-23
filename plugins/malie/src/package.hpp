#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/Malie/ArcLIB.cs (unencrypted LIB\0 directory layout).
inline bool mountMalieLib(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[16];
    if (fileSize < 16 || !readExactAt(f, 0, h, sizeof(h)) || memcmp(h, "LIB\0", 4))
        return false;
    unsigned count = le16(h + 8);
    if (!count || 16ull + u64(count) * 0x30ull > fileSize)
        return false;
    u64 dataOff = 16ull + u64(count) * 0x30ull;
    vector<u8> table(static_cast<size_t>(count) * 0x30);
    if (!readExactAt(f, 16, table.data(), table.size()))
        return false;
    out.format = "Malie LIB";
    out.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        const u8 *e = table.data() + size_t(i) * 0x30;
        u64 sz = le(e + 0x24);
        u64 off = le(e + 0x28);
        if (off < dataOff || off + sz > fileSize)
            return false;
        out.entries.push_back({fixedString(e, 0x24), off, sz});
    }
    return true;
}
} // namespace ocha::pack
