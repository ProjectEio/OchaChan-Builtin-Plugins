#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Tanuki Soft TAC archive header validator.
inline bool mountTanukiTacHeader(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[16];
    if (fileSize < 16 || !readExactAt(f, 0, h, 16) || memcmp(h, "TArc", 4))
        return false;
    u32 count = le(h + 8);
    if (!count || count > 200000)
        return false;
    out.format = "Tanuki TAC";
    out.entries.push_back({"__tac__", 16, fileSize - 16});
    return true;
}
} // namespace ocha::pack
