#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/Xuse/ArcXARC.cs (XARC archive layout).
inline bool mountXuseXarc(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[12];
    if (fileSize < 12 || !readExactAt(f, 0, h, 12) || memcmp(h, "XARC", 4))
        return false;
    u32 count = le(h + 4);
    u32 firstOff = le(h + 8);
    if (!count || count > 200000 || u64(count) * 4ull + 10ull != firstOff || firstOff >= fileSize)
        return false;
    vector<u8> offs(static_cast<size_t>(count) * 4);
    if (!readExactAt(f, 8, offs.data(), offs.size()))
        return false;
    out.format = "Xuse XARC";
    out.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        u64 base = le(offs.data() + size_t(i) * 4);
        u8 dh[0x20];
        if (base < firstOff || base + 0x20 > fileSize || !readExactAt(f, base, dh, 0x20) ||
            memcmp(dh, "DATA", 4))
            return false;
        unsigned nameLen = le16(dh + 0x18);
        u64 sz = le(dh + 0x1c);
        if (!nameLen || nameLen > 1024 || base + 0x22 + nameLen + sz > fileSize)
            return false;
        string name(nameLen, '\0');
        if (!readExactAt(f, base + 0x20, name.data(), nameLen))
            return false;
        out.entries.push_back({std::move(name), base + 0x22 + nameLen, sz});
    }
    return true;
}
} // namespace ocha::pack
