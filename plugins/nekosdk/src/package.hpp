#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/NekoSDK/ArcPAK.cs (NEKOPACK4A / 4S full entry table parser).
inline bool mountNekoSdk(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[16];
    if (fileSize < 16 || !readExactAt(f, 0, h, 16) || memcmp(h, "NEKOPACK4", 9))
        return false;
    u8 ver = h[9];
    u64 idxOff = 0, idxLen = 0;
    if (ver == 'A') {
        idxOff = 0x0e;
        idxLen = le(h + 0x0a);
    } else if (ver == 'S') {
        idxOff = 0x0a;
        idxLen = u64(le(h + 0x0a)) + 12;
    } else {
        return false;
    }
    if (!idxLen || idxLen > 32ull * 1024 * 1024 || idxOff + idxLen > fileSize)
        return false;
    vector<u8> idx(static_cast<size_t>(idxLen));
    if (!readExactAt(f, idxOff, idx.data(), idx.size()))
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
        int32_t key = 0;
        for (u32 i = 0; i < nameLen; ++i)
            key += static_cast<int8_t>(idx[pos + i]);
        string name = fixedString(idx.data() + pos, nameLen);
        pos += nameLen;
        u64 off = le(idx.data() + pos) ^ static_cast<u32>(key);
        u64 sz = le(idx.data() + pos + 4) ^ static_cast<u32>(key);
        pos += 8;
        if (name.empty() || off > fileSize || sz > fileSize - off)
            return false;
        entries.push_back({std::move(name), off, sz});
    }
    if (entries.empty())
        return false;
    out.format = ver == 'A' ? "NekoSDK NEKOPACK4A" : "NekoSDK NEKOPACK4S";
    out.entries = std::move(entries);
    return true;
}

// Per morkt/GARbro ArcFormats/NekoSDK/ArcPAK.cs (NEKOPACK4A / 4S header validator).
inline bool mountNekoSdkHeader(FILE *f, u64 fileSize, MountedPack &out) {
    if (mountNekoSdk(f, fileSize, out))
        return true;
    u8 h[16];
    if (fileSize < 16 || !readExactAt(f, 0, h, 16) || memcmp(h, "NEKOPACK4", 9))
        return false;
    u8 ver = h[9];
    u64 idxOff = 0, idxLen = 0;
    if (ver == 'A') {
        idxOff = 0x0e;
        idxLen = le(h + 0x0a);
    } else if (ver == 'S') {
        idxOff = 0x0a;
        idxLen = u64(le(h + 0x0a)) + 12;
    } else {
        return false;
    }
    if (!idxLen || idxOff + idxLen > fileSize)
        return false;
    out.format = ver == 'A' ? "NekoSDK NEKOPACK4A" : "NekoSDK NEKOPACK4S";
    out.entries.push_back({"__index__", idxOff, idxLen});
    return true;
}
} // namespace ocha::pack
