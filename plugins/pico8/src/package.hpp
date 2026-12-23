#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// PICO-8 cartridge validator (.p8 text header or .p8.png PNG IHDR header).
inline bool mountPico8Header(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[24];
    if (fileSize < 16 || !readExactAt(f, 0, h, min<u64>(24, fileSize)))
        return false;
    if (!memcmp(h, "pico-8 cartridge", 16)) {
        out.format = "PICO-8 text cart";
        out.entries.push_back({"__p8__", 0, fileSize});
        return true;
    }
    if (fileSize >= 24 && !memcmp(h, "\x89PNG\r\n\x1a\n", 8) && !memcmp(h + 12, "IHDR", 4)) {
        out.format = "PICO-8 PNG cart";
        out.entries.push_back({"__p8_png__", 0, fileSize});
        return true;
    }
    return false;
}
} // namespace ocha::pack
