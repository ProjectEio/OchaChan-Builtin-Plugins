#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/ExHibit/ArcGRP.cs (AiFS TOC archive directory parser).
inline bool mountExhibitAifs(FILE *f, u64 fileSize, u32 arcIndex, MountedPack &out) {
    u8 h[16];
    if (fileSize < 0x20 || !readExactAt(f, 0, h, 16) || memcmp(h, "AiFS", 4))
        return false;
    u32 resCount = le(h + 0x0C);
    if (!resCount || resCount < arcIndex || resCount > 65536)
        return false;
    u64 idxOff = 0x10;
    for (u32 i = 0; i < resCount && idxOff + 0x10 <= fileSize; ++i) {
        u8 sec[0x10];
        if (!readExactAt(f, idxOff, sec, 0x10))
            return false;
        u32 num = le(sec);
        if (num == 0x01000000u) {
            idxOff += 4;
            if (idxOff + 0x10 > fileSize || !readExactAt(f, idxOff, sec, 0x10))
                return false;
            num = le(sec);
        }
        u32 startIdx = le(sec + 4);
        u32 count = le(sec + 0x0C);
        if (num == arcIndex) {
            if (!count || count > 200000 || idxOff + 0x10 + u64(count) * 8ull > fileSize)
                return false;
            vector<u8> table(static_cast<size_t>(count) * 8);
            if (!readExactAt(f, idxOff + 0x10, table.data(), table.size()))
                return false;
            vector<PackedFile> entries;
            entries.reserve(count);
            for (u32 j = 0; j < count; ++j) {
                u64 off = le(table.data() + size_t(j) * 8);
                u64 sz = le(table.data() + size_t(j) * 8 + 4);
                if (!sz)
                    continue;
                char name[32];
                snprintf(name, sizeof(name), "%05u.ogg", startIdx + j);
                entries.push_back({name, off, sz});
            }
            if (entries.empty())
                return false;
            out.format = "ExHIBIT AiFS";
            out.entries = std::move(entries);
            return true;
        }
        idxOff += 0x10 + u64(count) * 8ull;
    }
    return false;
}

// Per morkt/GARbro ArcFormats/ExHibit/ImageGYU.cs (36-byte GYU\x1a header).
inline bool mountExhibitGyuHeader(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[36];
    if (fileSize < 36 || !readExactAt(f, 0, h, 36) || memcmp(h, "GYU\x1a", 4))
        return false;
    u32 bpp = le(h + 12);
    u32 width = le(h + 16);
    u32 height = le(h + 20);
    u32 dataSz = le(h + 24);
    u32 alphaSz = le(h + 28);
    u32 palSz = le(h + 32);
    if (!width || !height || width > 16384 || height > 16384 || (bpp != 8 && bpp != 24 && bpp != 32))
        return false;
    if (36ull + dataSz + alphaSz + palSz > fileSize)
        return false;
    out.format = "ExHIBIT GYU";
    out.entries.push_back({"__gyu__", 36, dataSz});
    return true;
}
} // namespace ocha::pack
