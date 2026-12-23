#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/RealLive/ArcSEEN.cs (PACK/SEEN.TXT 0x20-stride table).
inline bool mountRealLiveSeen(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[0x20];
    if (fileSize < 0x40 || !readExactAt(f, 0, h, 0x20))
        return false;
    u32 count = le(h + 0x10);
    u64 idxSize = u64(count) * 0x20ull;
    if (!count || count > 200000 || 0x20ull + idxSize > fileSize ||
        idxSize > 64ull * 1024 * 1024)
        return false;
    vector<u8> table(static_cast<size_t>(idxSize));
    if (!readExactAt(f, 0x20, table.data(), table.size()))
        return false;
    vector<PackedFile> entries;
    entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        const u8 *e = table.data() + size_t(i) * 0x20;
        u64 sz = le(e + 0x14);
        if (!sz)
            continue;
        string name = fixedString(e, 0x10);
        u64 off = le(e + 0x10);
        if (name.empty() || off > fileSize || sz > fileSize - off)
            return false;
        entries.push_back({std::move(name), off, sz});
    }
    if (entries.empty())
        return false;
    out.format = "RealLive SEEN";
    out.entries = std::move(entries);
    return true;
}

// Per morkt/GARbro ArcFormats/RealLive/ArcSEEN.cs (PACK LZ decompression).
inline bool unpackRealLivePack(const u8 *src, size_t srcLen, vector<u8> &out) {
    out.clear();
    if (srcLen < 0x10 || memcmp(src, "PACK", 4) != 0)
        return false;
    u32 unpackedSize = le(src + 8);
    if (!unpackedSize || unpackedSize > (32u << 20))
        return false;
    out.resize(unpackedSize);
    size_t pos = 0x10, dst = 0;
    u8 bits = 0, mask = 0;
    while (dst < unpackedSize) {
        mask >>= 1;
        if (mask == 0) {
            if (pos >= srcLen)
                return false;
            bits = src[pos++];
            mask = 0x80;
        }
        if (bits & mask) {
            if (pos >= srcLen)
                return false;
            out[dst++] = src[pos++];
        } else {
            if (pos + 2 > srcLen)
                return false;
            unsigned v = le16(src + pos);
            pos += 2;
            size_t count = size_t(v & 0xFu) + 2;
            size_t off = size_t(v >> 4) + 1;
            if (off > dst)
                return false;
            for (size_t i = 0; i < count && dst < unpackedSize; ++i)
                out[dst] = out[dst - off], ++dst;
        }
    }
    return true;
}

// VisualArt's RealLive KOEPAC voice archive header validator.
inline bool mountRealLiveKoeHeader(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[16];
    if (fileSize < 16 || !readExactAt(f, 0, h, 16) || memcmp(h, "KOEPAC", 6))
        return false;
    out.format = "RealLive KOEPAC";
    out.entries.push_back({"__koe__", 16, fileSize - 16});
    return true;
}
} // namespace ocha::pack
