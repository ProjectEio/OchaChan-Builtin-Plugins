#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// AI6WIN ARC full index parser (automatic key recovery per ArcAi5Win scheme).
struct Ai6Scheme {
    u32 nameLength;
    u8 nameKey;
    u32 sizeKey;
    u32 offsetKey;
};

inline bool mountAi6WinWithScheme(FILE *f, u64 fileSize, const Ai6Scheme &scheme,
                                  MountedPack &out) {
    u8 h[4];
    if (fileSize < 12 || !readExactAt(f, 0, h, 4))
        return false;
    u32 count = le(h);
    u64 stride = u64(scheme.nameLength) + 12ull;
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
        // AI6WIN layout: name[nameLength] + unpackedSize(4) + packedSize(4) + offset(4)
        u64 sz = le(e + scheme.nameLength + 4) ^ scheme.sizeKey;
        u64 off = le(e + scheme.nameLength + 8) ^ scheme.offsetKey;
        if (off < 4ull + idxSize || off > fileSize || sz > fileSize - off)
            return false;
        entries.push_back({std::move(name), off, sz});
    }
    out.format = "AI6WIN ARC";
    out.entries = std::move(entries);
    return !out.entries.empty();
}

inline bool mountAi6WinArc(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[4];
    if (fileSize < 12 || !readExactAt(f, 0, h, 4))
        return false;
    u32 count = le(h);
    if (count < 2 || count > 200000)
        return false;
    for (u32 nameLen : {260u, 256u}) {
        u64 stride = u64(nameLen) + 12ull;
        u64 dataOff = 4ull + u64(count) * stride;
        if (dataOff > fileSize)
            continue;
        u8 nk = 0, bFirst[12]{}, bSecondOff[4]{};
        if (!readExactAt(f, 3ull + nameLen, &nk, 1) ||
            !readExactAt(f, 4ull + nameLen, bFirst, 12) ||
            !readExactAt(f, 4ull + stride + nameLen + 8, bSecondOff, 4))
            continue;
        u32 offsetKey = u32(dataOff) ^ le(bFirst + 8);
        u32 secondOff = le(bSecondOff) ^ offsetKey;
        if (secondOff < dataOff || secondOff >= fileSize)
            continue;
        u32 sizeKey = (secondOff - u32(dataOff)) ^ le(bFirst + 4);
        Ai6Scheme s{nameLen, nk, sizeKey, offsetKey};
        if (mountAi6WinWithScheme(f, fileSize, s, out))
            return true;
    }
    return false;
}

// AI6WIN ARC header validator (count + fixed entry table bounds).
inline bool mountAi6WinArcHeader(FILE *f, u64 fileSize, MountedPack &out) {
    if (mountAi6WinArc(f, fileSize, out))
        return true;
    u8 h[4];
    if (fileSize < 4 + 260 + 12 || !readExactAt(f, 0, h, 4))
        return false;
    u32 count = le(h);
    if (!count || count > 200000 || 4ull + u64(count) * (260ull + 12ull) > fileSize)
        return false;
    out.format = "AI6WIN ARC";
    out.entries.push_back({"__arc__", 4, u64(count) * (260ull + 12ull)});
    return true;
}
} // namespace ocha::pack
