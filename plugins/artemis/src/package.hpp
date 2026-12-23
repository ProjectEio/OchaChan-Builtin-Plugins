#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
inline bool mountPfs(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[15]{};
    if (fileSize < 15 || !readExactAt(f, 0, h, 15))
        return false;
    if (memcmp(h, "pf2", 3) && memcmp(h, "pf6", 3) && memcmp(h, "pf8", 3) &&
        memcmp(h, "pf4", 3) && memcmp(h, "pf5", 3) && memcmp(h, "pf9", 3))
        return false;
    // Per morkt/GARbro ArcFormats/Artemis/ArcPFS.cs:
    // pf2 has count at 0x0B, index_offset=8, reserved=12 (stride +0x10).
    // pf4/5/6/8/9 have count at 0x07, index_offset=4, reserved=4 (stride +0x08).
    bool isPf2 = h[2] == '2';
    u32 indexSize = le(h + 3);
    u32 count = le(h + (isPf2 ? 11 : 7));
    if (!count || count > 200000 || indexSize > 32u * 1024 * 1024 || 7ull + indexSize > fileSize)
        return false;
    vector<u8> idx(indexSize);
    if (!readExactAt(f, 7, idx.data(), idx.size()))
        return false;
    size_t pos = isPf2 ? 8 : 4;
    size_t reserved = isPf2 ? 12 : 4;
    out.format = string("Artemis ") + string(reinterpret_cast<const char *>(h), 3);
    out.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        if (pos + 4 > idx.size())
            return false;
        u32 nameLen = le(idx.data() + pos);
        pos += 4;
        if (!nameLen || nameLen > 1024 || pos + nameLen + reserved + 8 > idx.size())
            return false;
        string name(reinterpret_cast<const char *>(idx.data() + pos), nameLen);
        pos += nameLen + reserved;
        u64 off = le(idx.data() + pos);
        u64 sz = le(idx.data() + pos + 4);
        pos += 8;
        if (off + sz > fileSize)
            return false;
        out.entries.push_back({std::move(name), off, sz});
    }
    return true;
}
} // namespace ocha::pack
