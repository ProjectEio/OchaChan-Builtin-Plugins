#pragma once
#include "archive_index.hpp"
#include <algorithm>

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/FlyingShine/ArcPD.cs (PackOnly/PackPlus layout).
inline bool mountFlyingShinePd(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[0x48];
    if (fileSize < 0x48 || !readExactAt(f, 0, h, sizeof(h)) ||
        (memcmp(h, "PackOnly", 8) && memcmp(h, "PackPlus", 8)))
        return false;
    u64 count = le64(h + 0x40);
    if (!count || count > 200000 || 0x48ull + u64(count) * 0x90ull > fileSize)
        return false;
    vector<u8> table(static_cast<size_t>(count) * 0x90);
    if (!readExactAt(f, 0x48, table.data(), table.size()))
        return false;
    out.format = memcmp(h, "PackOnly", 8) ? "FlyingShine PackPlus" : "FlyingShine PackOnly";
    vector<std::pair<u64, u64>> ranges;
    out.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        const u8 *e = table.data() + size_t(i) * 0x90;
        u64 off = le64(e + 0x80);
        u64 sz = le64(e + 0x88);
        if (!sz || !e[0] || off < 0x48ull + u64(count) * 0x90ull || off > fileSize ||
            sz > fileSize - off)
            return false;
        ranges.emplace_back(off, off + sz);
        out.entries.push_back({fixedString(e, 0x80), off, sz});
    }
    std::sort(ranges.begin(), ranges.end());
    for (size_t i = 1; i < ranges.size(); ++i)
        if (ranges[i].first < ranges[i - 1].second)
            return false;
    return true;
}
} // namespace ocha::pack
