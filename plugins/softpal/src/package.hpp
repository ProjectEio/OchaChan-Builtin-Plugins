#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/Softpal/ArcVAFS.cs (VAFS offset table layout).
inline bool mountSoftpalVafs(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[20];
    if (fileSize < 20 || !readExactAt(f, 0, h, 20) || memcmp(h, "VAFS", 4))
        return false;
    u32 dataOffset = le(h + 0x10);
    if (dataOffset <= 0x10 || dataOffset >= fileSize || (dataOffset - 0x10) % 4 != 0)
        return false;
    u32 count = (dataOffset - 0x10) / 4;
    if (!count || count > 200000)
        return false;
    vector<u8> table(static_cast<size_t>(count) * 4);
    if (!readExactAt(f, 0x10, table.data(), table.size()))
        return false;
    out.format = "Softpal VAFS";
    out.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        u64 off = le(table.data() + size_t(i) * 4);
        u64 next = (i + 1 < count) ? le(table.data() + size_t(i + 1) * 4) : fileSize;
        if (next == 0)
            next = fileSize;
        if (off < dataOffset || next < off || next > fileSize)
            return false;
        out.entries.push_back({"entry_" + to_string(i), off, next - off});
    }
    return !out.entries.empty();
}
} // namespace ocha::pack
