#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/SHSystem/ArcHXP.cs (Him4 / SHS6 offset table).
inline bool mountShSystemHxp(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[8];
    if (fileSize < 12 || !readExactAt(f, 0, h, 8))
        return false;
    bool isHim4 = !memcmp(h, "Him4", 4);
    bool isShs6 = !memcmp(h, "SHS6", 4);
    if (!isHim4 && !isShs6)
        return false;
    u32 count = le(h + 4);
    if (!count || count > 200000 || 8ull + u64(count) * 4ull > fileSize)
        return false;
    vector<u8> offs(static_cast<size_t>(count) * 4);
    if (!readExactAt(f, 8, offs.data(), offs.size()))
        return false;
    out.format = isHim4 ? "SH System Him4" : "SH System SHS6";
    out.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        u64 off = le(offs.data() + size_t(i) * 4);
        u64 next = (i + 1 < count) ? le(offs.data() + size_t(i + 1) * 4) : fileSize;
        if (off < 8ull + u64(count) * 4ull || off >= fileSize || next < off || next > fileSize)
            return false;
        out.entries.push_back({"entry_" + to_string(i), off, next - off});
    }
    return true;
}
} // namespace ocha::pack
