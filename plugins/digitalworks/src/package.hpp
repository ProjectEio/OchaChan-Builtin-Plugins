#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/DigitalWorks/ArcPAC.cs (companion PPAC-HED index parser).
inline bool mountDigitalWorksHed(FILE *hedFile, u64 hedSize, u64 pacSize, MountedPack &out) {
    u8 h[16];
    if (hedSize < 0x30 || !readExactAt(hedFile, 0, h, 16) || memcmp(h, "PPAC-HED", 8))
        return false;
    size_t count = static_cast<size_t>((hedSize - 0x10) / 0x20ull);
    if (!count || count > 200000)
        return false;
    vector<u8> idx(count * 0x20);
    if (!readExactAt(hedFile, 0x10, idx.data(), idx.size()))
        return false;
    vector<PackedFile> entries;
    entries.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        const u8 *e = idx.data() + i * 0x20;
        string name = fixedString(e, 0x10);
        u64 off = 0x10ull + le(e + 0x10);
        u64 sz = le(e + 0x14);
        if (name.empty() || off > pacSize || sz > pacSize - off)
            return false;
        entries.push_back({std::move(name), off, sz});
    }
    out.format = "DigitalWorks PPAC";
    out.entries = std::move(entries);
    return !out.entries.empty();
}

// Per morkt/GARbro ArcFormats/DigitalWorks/ArcPAC.cs (PPAC-HED index + PPAC-PAC header).
inline bool mountDigitalWorksHeader(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[16];
    if (fileSize < 16 || !readExactAt(f, 0, h, 16) || memcmp(h, "PPAC-PAC", 8))
        return false;
    out.format = "DigitalWorks PPAC";
    out.entries.push_back({"__data__", 16, fileSize - 16});
    return true;
}
} // namespace ocha::pack
