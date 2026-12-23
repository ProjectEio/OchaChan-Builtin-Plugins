#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Gpc7: an absolute offset vector, then a stored and expanded size per slot.
// Keep the offset and size of the actual payload, not its two size fields.
inline bool mountSuperNekoXGpc7(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[8];
    if (fileSize < 12 || !readExactAt(f, 0, h, sizeof h) || memcmp(h, "Gpc7", 4))
        return false;
    u32 count = le(h + 4);
    u64 first = 8 + u64(count) * 4;
    if (!count || count > 200000 || first + u64(count) * 8 > fileSize)
        return false;
    vector<u8> table(size_t(count) * 4);
    if (!readExactAt(f, 8, table.data(), table.size()))
        return false;
    out.format = "Super NekoX Gpc7";
    out.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        u64 start = le(table.data() + i * 4);
        u64 end = i + 1 < count ? le(table.data() + i * 4 + 4) : fileSize;
        if (start < first || end > fileSize || start + 8 > end ||
            !readExactAt(f, start, h, sizeof h))
            return false;
        u32 stored = le(h), expanded = le(h + 4);
        if (!expanded || start + 8 + (stored ? stored : expanded) != end)
            return false;
        out.entries.push_back({"entry_" + to_string(i), start + 8, end - start - 8});
    }
    return true;
}
} // namespace ocha::pack
