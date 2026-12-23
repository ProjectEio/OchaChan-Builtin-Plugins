#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// GEM / vnengine AXRe archive header validator.
inline bool mountGemAxrHeader(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[16];
    if (fileSize <= 16 || !readExactAt(f, 0, h, 16) || memcmp(h, "AXRe", 4))
        return false;
    out.format = "GEM AXRe";
    out.entries.push_back({"__axr__", 4, fileSize - 4});
    return true;
}
} // namespace ocha::pack
