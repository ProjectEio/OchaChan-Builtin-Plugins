#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// RAD Game Tools Bink video container header (BIK* + fileSize - 8).
inline bool mountBinkHeader(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[16];
    if (fileSize < 44 || !readExactAt(f, 0, h, 16) || memcmp(h, "BIK", 3))
        return false;
    u32 bodySize = le(h + 4);
    if (!bodySize || 8ull + bodySize > fileSize)
        return false;
    out.format = "RAD Bink";
    out.entries.push_back({"__video__", 8, bodySize});
    return true;
}
} // namespace ocha::pack
