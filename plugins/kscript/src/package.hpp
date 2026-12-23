#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/KScript/ArcKPC.cs (SCRPACK1 XOR-0x45 full entry table parser).
inline bool mountKscript(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[16];
    if (fileSize < 0x20 || !readExactAt(f, 0, h, sizeof(h)) || memcmp(h, "SCRPACK1", 8))
        return false;
    u32 count = le(h + 8);
    u32 indexSize = le(h + 0x0c);
    if (!count || count > 200000 || indexSize < u64(count) * 0x20ull ||
        indexSize > 64u * 1024 * 1024 || 0x20ull + indexSize > fileSize)
        return false;
    vector<u8> idx(indexSize);
    if (!readExactAt(f, 0x20, idx.data(), idx.size()))
        return false;
    for (auto &b : idx)
        b ^= 0x45;
    vector<PackedFile> entries;
    entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        const u8 *e = idx.data() + size_t(i) * 0x20;
        string name = fixedString(e, 0x18);
        u64 off = le(e + 0x18);
        u64 sz = le(e + 0x1C);
        if (name.find_first_not_of(" \t\r\n") == string::npos || off < 0x20ull + indexSize ||
            off > fileSize || sz > fileSize - off)
            return false;
        entries.push_back({std::move(name), off, sz});
    }
    out.format = "KScript SCRPACK1";
    out.entries = std::move(entries);
    return !out.entries.empty();
}
} // namespace ocha::pack
