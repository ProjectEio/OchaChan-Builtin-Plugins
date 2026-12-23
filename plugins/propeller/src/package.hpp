#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/Propeller/ArcMPK.cs (MPK XOR-keyed archive parser).
inline bool mountPropellerMpk(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[8];
    if (fileSize < 8 || !readExactAt(f, 0, h, 8))
        return false;
    u32 indexOff = le(h);
    u32 count = le(h + 4);
    u64 indexSize = u64(count) * 0x28ull;
    if (indexOff < 8 || indexOff >= fileSize || !count || count > 200000 ||
        indexSize > fileSize - indexOff)
        return false;
    vector<u8> idx(static_cast<size_t>(indexSize));
    if (!readExactAt(f, indexOff, idx.data(), idx.size()))
        return false;
    u8 key = idx[0x1F];
    for (auto &b : idx)
        b ^= key;
    out.format = "Propeller MPK";
    out.entries.clear();
    out.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        const u8 *e = idx.data() + size_t(i) * 0x28;
        size_t nameOff = e[0] == '\\' ? 1 : 0;
        string name = fixedString(e + nameOff, 0x20 - nameOff);
        u64 off = le(e + 0x20);
        u64 sz = le(e + 0x24);
        if (name.empty() || off > fileSize || sz > fileSize - off)
            return false;
        out.entries.push_back({std::move(name), off, sz});
    }
    return !out.entries.empty();
}

// Propeller PAK0 archive header validator.
inline bool mountPropellerPak0Header(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[16];
    if (fileSize < 16 || !readExactAt(f, 0, h, 16) || memcmp(h, "PAK0", 4))
        return false;
    out.format = "Propeller PAK0";
    out.entries.push_back({"__pak__", 4, fileSize - 4});
    return true;
}
} // namespace ocha::pack
