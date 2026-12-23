#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/elf/ArcAi5Win.cs (explicit scheme + automatic GuessSchemes).
struct Ai5Scheme {
    u32 nameLength;
    u8 nameKey;
    u32 sizeKey;
    u32 offsetKey;
};

inline bool mountAi5WinWithScheme(FILE *f, u64 fileSize, const Ai5Scheme &scheme,
                                  MountedPack &out) {
    u8 h[4];
    if (fileSize < 12 || !readExactAt(f, 0, h, 4))
        return false;
    u32 count = le(h);
    u64 stride = u64(scheme.nameLength) + 8ull;
    u64 idxSize = u64(count) * stride;
    if (!count || count > 200000 || 4ull + idxSize > fileSize || idxSize > (64ull << 20))
        return false;
    vector<u8> table(static_cast<size_t>(idxSize));
    if (!readExactAt(f, 4, table.data(), table.size()))
        return false;
    vector<PackedFile> entries;
    entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        const u8 *e = table.data() + size_t(i) * static_cast<size_t>(stride);
        string name;
        name.reserve(scheme.nameLength);
        for (u32 k = 0; k < scheme.nameLength; ++k) {
            u8 c = e[k] ^ scheme.nameKey;
            if (!c)
                break;
            if (c < 0x20)
                return false;
            name.push_back(static_cast<char>(c));
        }
        if (name.empty())
            return false;
        u64 sz = le(e + scheme.nameLength) ^ scheme.sizeKey;
        u64 off = le(e + scheme.nameLength + 4) ^ scheme.offsetKey;
        if (off < 4ull + idxSize || off > fileSize || sz > fileSize - off)
            return false;
        entries.push_back({std::move(name), off, sz});
    }
    out.format = "AI5WIN ARC";
    out.entries = std::move(entries);
    return !out.entries.empty();
}

inline bool mountAi5WinArc(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[4];
    if (fileSize < 12 || !readExactAt(f, 0, h, 4))
        return false;
    u32 count = le(h);
    if (!count || count > 200000 || count < 2)
        return false;
    for (u32 nameLen : {0x14u, 0x1Eu, 0x20u, 0x100u}) {
        u64 stride = u64(nameLen) + 8ull;
        u64 dataOff = 4ull + u64(count) * stride;
        if (dataOff > fileSize || 4ull + 2ull * stride > fileSize)
            continue;
        u8 bNameKey = 0;
        u8 bFirst[8]{}, bSecondOff[4]{};
        if (!readExactAt(f, 3ull + nameLen, &bNameKey, 1) ||
            !readExactAt(f, 4ull + nameLen, bFirst, 8) ||
            !readExactAt(f, stride * 2ull, bSecondOff, 4))
            continue;
        u32 offsetKey = u32(dataOff) ^ le(bFirst + 4);
        u32 secondOff = le(bSecondOff) ^ offsetKey;
        if (secondOff < dataOff || secondOff >= fileSize)
            continue;
        u32 sizeKey = (secondOff - u32(dataOff)) ^ le(bFirst);
        if (!offsetKey && !sizeKey)
            continue;
        Ai5Scheme s{nameLen, bNameKey, sizeKey, offsetKey};
        if (mountAi5WinWithScheme(f, fileSize, s, out))
            return true;
    }
    return false;
}

// AI5WIN ARC header validator (count + fixed entry table bounds).
inline bool mountAi5WinArcHeader(FILE *f, u64 fileSize, MountedPack &out) {
    if (mountAi5WinArc(f, fileSize, out))
        return true;
    u8 h[4];
    if (fileSize < 4 + 20 + 12 || !readExactAt(f, 0, h, 4))
        return false;
    u32 count = le(h);
    if (!count || count > 200000 || 4ull + u64(count) * 32ull > fileSize)
        return false;
    out.format = "AI5WIN ARC";
    out.entries.push_back({"__arc__", 4, u64(count) * 32ull});
    return true;
}
} // namespace ocha::pack
