#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/Circus/ArcPCK.cs (PCK/CIRCUS full entry table parser).
inline bool mountCircusPck(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[8];
    if (fileSize < 12 || !readExactAt(f, 0, h, 8))
        return false;
    u32 count = le(h);
    u32 firstOffset = le(h + 4);
    u64 indexBase = 4ull + u64(count) * 8ull;
    u64 indexEnd = indexBase + u64(count) * 0x40ull;
    if (!count || count > 200000 || firstOffset < indexEnd || firstOffset > fileSize ||
        u64(count) * 0x40ull > 64ull * 1024 * 1024)
        return false;
    vector<u8> table(static_cast<size_t>(u64(count) * 0x40ull));
    if (!readExactAt(f, indexBase, table.data(), table.size()))
        return false;
    if (le(table.data() + 0x38) != firstOffset)
        return false;
    vector<PackedFile> entries;
    entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        const u8 *e = table.data() + size_t(i) * 0x40;
        string name = fixedString(e, 0x38);
        u64 off = le(e + 0x38);
        u64 sz = le(e + 0x3C);
        if (name.empty() || off > fileSize || sz > fileSize - off)
            return false;
        entries.push_back({std::move(name), off, sz});
    }
    out.format = "Circus PCK";
    out.entries = std::move(entries);
    return !out.entries.empty();
}

// Circus PCK archive directory header validator (count + offset/size table).
inline bool mountCircusPckHeader(FILE *f, u64 fileSize, MountedPack &out) {
    if (mountCircusPck(f, fileSize, out))
        return true;
    u8 h[4];
    if (fileSize < 12 || !readExactAt(f, 0, h, 4))
        return false;
    u32 count = le(h);
    if (!count || count > 200000 || 4ull + u64(count) * 8ull > fileSize)
        return false;
    out.format = "Circus PCK";
    out.entries.push_back({"__pck__", 4, u64(count) * 8ull});
    return true;
}
} // namespace ocha::pack
