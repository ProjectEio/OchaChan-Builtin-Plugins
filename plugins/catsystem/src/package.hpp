#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
inline bool mountKif(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[8];
    if (fileSize < 8 || !readExactAt(f, 0, h, 8) || memcmp(h, "KIF\0", 4))
        return false;
    u32 count = le(h + 4);
    if (!count || count > 200000)
        return false;
    // Per morkt/GARbro ArcFormats/CatSystem/ArcINT.cs: unencrypted archives
    // use either 32-byte (stride 40) or 64-byte (stride 72) fixed filenames.
    for (size_t nameLen : {size_t(32), size_t(64)}) {
        size_t stride = nameLen + 8;
        if (8ull + u64(count) * stride > fileSize)
            continue;
        vector<u8> table(size_t(count) * stride);
        if (!readExactAt(f, 8, table.data(), table.size()))
            continue;
        vector<PackedFile> entries;
        entries.reserve(count);
        bool ok = true;
        for (u32 i = 0; i < count; ++i) {
            const u8 *e = table.data() + size_t(i) * stride;
            string name = fixedString(e, nameLen);
            u64 off = le(e + nameLen);
            u64 sz = le(e + nameLen + 4);
            u64 entryEnd = 8ull + u64(i + 1) * stride;
            if (name.empty() || off < entryEnd || off + sz > fileSize) {
                ok = false;
                break;
            }
            entries.push_back({std::move(name), off, sz});
        }
        if (ok && !entries.empty()) {
            out.format = "CatSystem2 KIF";
            out.entries = std::move(entries);
            return true;
        }
    }
    return false;
}
} // namespace ocha::pack
