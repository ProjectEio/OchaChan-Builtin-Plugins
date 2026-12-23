#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per vn-tools/arc_unpacker nekopack/nekopack4_archive_decoder.cc (NEKOPACK4A full parser).
inline bool mountNekopack4A(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[14];
    if (fileSize < 14 || !readExactAt(f, 0, h, 14) || memcmp(h, "NEKOPACK4A", 10))
        return false;
    u32 idxLen = le(h + 10);
    if (!idxLen || idxLen > (32u << 20) || 14ull + idxLen > fileSize)
        return false;
    vector<u8> idx(idxLen);
    if (!readExactAt(f, 14, idx.data(), idx.size()))
        return false;
    vector<PackedFile> entries;
    size_t pos = 0;
    while (pos + 4 <= idx.size() && entries.size() < 200000) {
        u32 nameLen = le(idx.data() + pos);
        pos += 4;
        if (!nameLen)
            break;
        if (nameLen > 256 || pos + nameLen + 8 > idx.size())
            return false;
        string name = fixedString(idx.data() + pos, nameLen);
        u32 key = 0;
        for (u8 c : name)
            key += c;
        pos += nameLen;
        u64 off = le(idx.data() + pos) ^ key;
        u64 sz = le(idx.data() + pos + 4) ^ key;
        pos += 8;
        if (name.empty() || off > fileSize || sz > fileSize - off)
            return false;
        entries.push_back({std::move(name), off, sz});
    }
    if (entries.empty())
        return false;
    out.format = "NEKOPACK4A";
    out.entries = std::move(entries);
    return true;
}

// Per morkt/GARbro ArcFormats/Nekopack/ArcNEKO.cs (NEKOPACK header).
inline bool mountNekopackHeader(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[0x18];
    if (fileSize < 0x18 || !readExactAt(f, 0, h, sizeof(h)) || memcmp(h, "NEKOPACK", 8))
        return false;
    u32 idxLen = le(h + 0x14);
    if (!idxLen || 0x18ull + idxLen > fileSize)
        return false;
    out.format = "NEKOPACK";
    out.entries.push_back({"__index__", 0x18, idxLen});
    return true;
}
} // namespace ocha::pack
