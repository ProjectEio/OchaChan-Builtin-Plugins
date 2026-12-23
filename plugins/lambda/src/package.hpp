#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/Lambda/ArcCLS.cs (CLS_FILELINK archive layout).
inline bool mountLambdaCls(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[0x20];
    if (fileSize < 0x20 || !readExactAt(f, 0, h, sizeof(h)) || memcmp(h, "CLS_FILELINK", 12))
        return false;
    u32 count = le(h + 0x10);
    u64 indexOff = le(h + 0x18);
    if (indexOff < 0x20 || !count || count > 200000 || indexOff + u64(count) * 0x40ull > fileSize)
        return false;
    vector<u8> table(static_cast<size_t>(count) * 0x40);
    if (!readExactAt(f, indexOff, table.data(), table.size()))
        return false;
    out.format = "Lambda CLS_FILELINK";
    out.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        const u8 *e = table.data() + size_t(i) * 0x40;
        u64 off = le(e + 0x2c);
        u64 sz = le(e + 0x30);
        if (off + sz > fileSize || (off < indexOff + table.size() && off + sz > indexOff))
            return false;
        out.entries.push_back({fixedString(e, 0x28), off, sz});
    }
    return true;
}
} // namespace ocha::pack
