#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/Entis/ArcNOA.cs (DirEntry root directory parser).
inline bool mountEntisNoa(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[0x54]{};
    if (fileSize < 0x54 || !readExactAt(f, 0, h, 0x54))
        return false;
    if ((memcmp(h, "Entis\x1a", 6) && memcmp(h, "VIST\x1a", 5)) || le(h + 8) != 0x02000400u)
        return false;
    if (memcmp(h + 0x40, "DirEntry", 8))
        return false;
    u64 dirSize = le64(h + 0x48);
    u32 count = le(h + 0x50);
    if (!count || count > 200000 || dirSize < 4 || 0x50ull + dirSize > fileSize)
        return false;
    u64 pos = 0x54;
    u64 base = 0x40;
    vector<PackedFile> entries;
    entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        u8 meta[36]{};
        if (pos + 36 > fileSize || !readExactAt(f, pos, meta, 36))
            return false;
        u64 sz = le(meta);
        u64 off = base + le64(meta + 16);
        u32 extraLen = le(meta + 32);
        pos += 36;
        if (pos + extraLen + 4 > fileSize)
            return false;
        pos += extraLen;
        u8 nl[4];
        if (!readExactAt(f, pos, nl, 4))
            return false;
        u32 nameLen = le(nl);
        pos += 4;
        if (!nameLen || nameLen > 4096 || pos + nameLen > fileSize)
            return false;
        string name(nameLen, '\0');
        if (!readExactAt(f, pos, name.data(), nameLen))
            return false;
        pos += nameLen;
        while (!name.empty() && name.back() == '\0')
            name.pop_back();
        if (off > fileSize || sz > fileSize - off || name.empty())
            return false;
        entries.push_back({std::move(name), off, sz});
    }
    out.format = h[0] == 'E' ? "Entis NOA" : "Entis VIST";
    out.entries = std::move(entries);
    return !out.entries.empty();
}

// Per morkt/GARbro ArcFormats/Entis/ArcNOA.cs (Entis\x1a / VIST\x1a header).
inline bool mountEntisNoaHeader(FILE *f, u64 fileSize, MountedPack &out) {
    if (mountEntisNoa(f, fileSize, out))
        return true;
    u8 h[16];
    if (fileSize < 16 || !readExactAt(f, 0, h, 16))
        return false;
    if (memcmp(h, "Entis\x1a", 6) && memcmp(h, "VIST\x1a", 5))
        return false;
    out.format = h[0] == 'E' ? "Entis NOA" : "Entis VIST";
    out.entries.push_back({"__noa__", 16, fileSize - 16});
    return true;
}
} // namespace ocha::pack
