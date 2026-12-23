#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/Favorite/ArcBIN.cs (BIN/FVP full entry table parser).
inline bool mountFvpBin(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[8];
    if (fileSize < 16 || !readExactAt(f, 0, h, 8))
        return false;
    u32 count = le(h);
    u32 namesSize = le(h + 4);
    u64 indexSize = u64(count) * 12ull;
    u64 namesBase = 8ull + indexSize;
    if (!count || count > 200000 || namesBase + namesSize > fileSize)
        return false;
    vector<u8> table(static_cast<size_t>(indexSize + namesSize));
    if (!readExactAt(f, 8, table.data(), table.size()))
        return false;
    const u8 *names = table.data() + static_cast<size_t>(indexSize);
    out.format = "FVP BIN";
    out.entries.clear();
    out.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        const u8 *e = table.data() + size_t(i) * 12;
        u32 nameOff = le(e);
        u64 off = le(e + 4);
        u64 sz = le(e + 8);
        if (nameOff >= namesSize || off > fileSize || sz > fileSize - off)
            return false;
        const char *ns = reinterpret_cast<const char *>(names + nameOff);
        size_t maxLen = namesSize - nameOff;
        const void *nul = memchr(ns, 0, maxLen);
        size_t len = nul ? static_cast<size_t>(static_cast<const char *>(nul) - ns) : maxLen;
        if (!len)
            return false;
        out.entries.push_back({string(ns, len), off, sz});
    }
    return !out.entries.empty();
}

// Favorite FVP archive entry count + table boundary validator.
inline bool mountFvpBinHeader(FILE *f, u64 fileSize, MountedPack &out) {
    if (mountFvpBin(f, fileSize, out))
        return true;
    u8 h[8];
    if (fileSize < 16 || !readExactAt(f, 0, h, 8))
        return false;
    u32 count = le(h);
    u32 namesSize = le(h + 4);
    if (!count || count > 200000 || 8ull + u64(count) * 12ull + namesSize > fileSize)
        return false;
    out.format = "FVP BIN";
    out.entries.push_back({"__bin__", 8, u64(count) * 12ull + namesSize});
    return true;
}
} // namespace ocha::pack
