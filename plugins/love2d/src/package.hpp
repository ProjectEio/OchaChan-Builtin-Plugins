#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// LÖVE (.love) ZIP local file header validator.
inline bool mountLove2dZipHeader(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[30];
    if (fileSize < 30 || !readExactAt(f, 0, h, 30) || memcmp(h, "PK\x03\x04", 4))
        return false;
    unsigned nameLen = le16(h + 26);
    unsigned extraLen = le16(h + 28);
    if (!nameLen || 30ull + nameLen + extraLen > fileSize)
        return false;
    out.format = "LOVE ZIP";
    out.entries.push_back({"__zip__", 0, fileSize});
    return true;
}
} // namespace ocha::pack
