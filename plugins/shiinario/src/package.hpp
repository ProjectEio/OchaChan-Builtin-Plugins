#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/ShiinaRio/ArcWARC1.0.cs (WARC 1.0 XOR 0xFE/0xE5 table).
inline bool mountShiinaWarc10(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[12];
    if (fileSize < 12 + 0x18 || !readExactAt(f, 0, h, 12) || memcmp(h, "WARC 1.0", 8))
        return false;
    u32 idxOff = le(h + 8);
    if (idxOff < 12 || idxOff >= fileSize)
        return false;
    u64 avail = fileSize - idxOff;
    if (avail > 0xC000ull)
        avail = 0xC000ull;
    size_t count = static_cast<size_t>(avail / 0x18ull);
    if (!count || count > 200000)
        return false;
    vector<u8> idx(count * 0x18);
    if (!readExactAt(f, idxOff, idx.data(), idx.size()))
        return false;
    for (size_t i = 0; i + 1 < idx.size(); i += 2) {
        idx[i] ^= 0xFE;
        idx[i + 1] ^= 0xE5;
    }
    vector<PackedFile> entries;
    entries.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        const u8 *e = idx.data() + i * 0x18;
        string name = fixedString(e, 0x10);
        u64 off = le(e + 0x10);
        u64 sz = le(e + 0x14);
        if (name.empty())
            break;
        if (off > fileSize || sz > fileSize - off)
            return false;
        entries.push_back({std::move(name), off, sz});
    }
    if (entries.empty())
        return false;
    out.format = "Shiina Rio WARC 1.0";
    out.entries = std::move(entries);
    return true;
}

// Per morkt/GARbro ArcFormats/ShiinaRio/ArcWARC.cs (WARC 1.x header validator).
inline bool mountShiinaWarcHeader(FILE *f, u64 fileSize, MountedPack &out) {
    if (mountShiinaWarc10(f, fileSize, out))
        return true;
    u8 h[16];
    if (fileSize < 16 || !readExactAt(f, 0, h, 16))
        return false;
    if (memcmp(h, "WARC 1.", 7))
        return false;
    u32 idxOff = 0xf182ad82u ^ le(h + 8);
    if (!idxOff || idxOff >= fileSize)
        return false;
    out.format = "Shiina Rio WARC";
    out.entries.push_back({"__index__", idxOff, fileSize - idxOff});
    return true;
}
} // namespace ocha::pack
