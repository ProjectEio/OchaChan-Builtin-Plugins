#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/Stack/ArcGPK.cs (STKFile0PIDX + STKFile0PACKFILE trailer).
inline bool mountStackGpkHeader(FILE *f, u64 fileSize, MountedPack &out) {
    if (fileSize <= 32)
        return false;
    u8 tail[32];
    if (!readExactAt(f, fileSize - 32, tail, 32))
        return false;
    if (memcmp(tail, "STKFile0PIDX", 12) || memcmp(tail + 16, "STKFile0PACKFILE", 16))
        return false;
    u32 idxSize = le(tail + 12);
    u64 idxEnd = fileSize - 32;
    if (!idxSize || idxSize > idxEnd)
        return false;
    out.format = "Stack GPK";
    out.entries.push_back({"STKFile0PIDX", idxEnd - idxSize, idxSize});
    return true;
}
} // namespace ocha::pack
