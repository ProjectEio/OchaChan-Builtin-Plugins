#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
inline bool mountLiarXfl(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[12];
    if (fileSize < 12 || !readExactAt(f, 0, h, 12) || memcmp(h, "LB\x01\x00", 4))
        return false;
    u32 dirSize = le(h + 4);
    u32 count = le(h + 8);
    u64 dataStart = 12ull + dirSize;
    if (!count || count > 200000 || u64(count) * 40ull > dirSize || dataStart > fileSize)
        return false;
    vector<u8> table(size_t(count) * 40);
    if (!readExactAt(f, 12, table.data(), table.size()))
        return false;
    out.format = "Liar-soft XFL";
    out.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        const u8 *e = table.data() + size_t(i) * 40;
        u64 off = dataStart + le(e + 32);
        u64 sz = le(e + 36);
        if (off + sz > fileSize)
            return false;
        out.entries.push_back({fixedString(e, 32), off, sz});
    }
    return true;
}
} // namespace ocha::pack
