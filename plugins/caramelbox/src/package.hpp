#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/CaramelBox/ArcARC4.cs (ARC4 header validator).
inline bool mountCaramelArc4Header(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[0x30];
    if (fileSize < 0x30 || !readExactAt(f, 0, h, sizeof(h)) || memcmp(h, "ARC4", 4))
        return false;
    if (le(h + 4) != 0x010000u)
        return false;
    u32 idxLen = le(h + 8);
    u32 align = le(h + 0x0c);
    u32 count = le(h + 0x10);
    u64 idxOff = le(h + 0x14);
    if (idxOff < sizeof(h) || !align || !count || count > 200000 || !idxLen ||
        idxOff + idxLen > fileSize)
        return false;
    u32 namesOff = le(h + 0x1c);
    u32 segOff = le(h + 0x24);
    if (namesOff <= idxOff || segOff <= idxOff)
        return false;
    out.format = "Caramel BOX ARC4";
    out.entries.push_back({"__index__", idxOff, idxLen});
    return true;
}
inline bool mountCaramelHeader(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[0x20];
    if (fileSize < sizeof(h) || !readExactAt(f, 0, h, sizeof(h)))
        return false;
    if (!memcmp(h, "ARC4", 4))
        return mountCaramelArc4Header(f, fileSize, out);
    if (memcmp(h, "arc3", 4))
        return false;
    u32 cluster = be32(h + 8);
    u64 offset = u64(cluster) * be32(h + 0x18);
    u32 size = be32(h + 0x1c);
    if (!cluster || !size || offset < sizeof(h) || offset > fileSize || size > fileSize - offset)
        return false;
    out.format = "Caramel BOX arc3";
    out.entries.push_back({"__index__", offset, size});
    return true;
}
} // namespace ocha::pack
