#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// RAD Game Tools Smacker video container header (SMK2 / SMK4).
inline bool mountSmackerHeader(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[16];
    if (fileSize < 104 || !readExactAt(f, 0, h, 16))
        return false;
    if (memcmp(h, "SMK2", 4) && memcmp(h, "SMK4", 4))
        return false;
    u32 width = le(h + 4);
    u32 height = le(h + 8);
    u32 frames = le(h + 12);
    if (!width || !height || !frames || width > 8192 || height > 8192)
        return false;
    out.format = h[3] == '4' ? "RAD Smacker 4" : "RAD Smacker 2";
    out.entries.push_back({"__video__", 104, fileSize - 104});
    return true;
}
} // namespace ocha::pack
