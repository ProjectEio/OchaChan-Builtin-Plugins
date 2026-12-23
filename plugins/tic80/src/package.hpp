#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// TIC-80 cartridge text header validator (Lua / JS / Wren / etc.).
inline bool mountTic80Header(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[16];
    if (fileSize < 16 || !readExactAt(f, 0, h, 16))
        return false;
    if (!memcmp(h, "-- title:", 9) || !memcmp(h, "// title:", 9)) {
        out.format = "TIC-80 cart";
        out.entries.push_back({"__tic__", 0, fileSize});
        return true;
    }
    return false;
}
} // namespace ocha::pack
