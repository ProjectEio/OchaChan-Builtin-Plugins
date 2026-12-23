#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/Ism/ArcISA.cs (ISM ARCHIVED header & record table).
inline bool mountIsmIsa(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[16];
    if (fileSize < 16 || !readExactAt(f, 0, h, 16) || memcmp(h, "ISM ARCHIVED", 12))
        return false;
    unsigned count = le16(h + 0x0c);
    unsigned version = le16(h + 0x0e);
    if (!count || count > 65000)
        return false;
    // Standard version 0 uses a 12-byte name + 20 metadata bytes;
    // version 1 uses 48-byte name + 16-byte metadata (64 bytes total).
    if (version > 1)
        return false;
    u32 nameLen = version == 1 ? 48u : 12u;
    u32 recordLen = version == 1 ? 64u : 32u;
    if (16ull + u64(count) * recordLen > fileSize)
        return false;
    vector<u8> table(static_cast<size_t>(count) * recordLen);
    if (!readExactAt(f, 16, table.data(), table.size()))
        return false;
    out.format = "ISM ARCHIVED";
    out.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        const u8 *e = table.data() + size_t(i) * recordLen;
        u64 off = le(e + nameLen + 4);
        u64 sz = le(e + nameLen + 8);
        if (off < 16ull + u64(count) * recordLen || off + sz > fileSize)
            return false;
        out.entries.push_back({fixedString(e, nameLen), off, sz});
    }
    return true;
}
} // namespace ocha::pack
