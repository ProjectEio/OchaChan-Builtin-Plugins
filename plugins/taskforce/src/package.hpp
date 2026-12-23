#pragma once
#include "archive_index.hpp"
#include <algorithm>
namespace ocha::pack {
// Each tskforce directory entry stores its expanded length before the length
// on disk. Zero-byte placeholders occur between actual audio resources.
template <class Visitor> bool visitTaskforceDat(FILE *f, u64 fileSize, Visitor visit) {
    u8 h[12];
    if (fileSize < 12 || !readExactAt(f, 0, h, 12) || memcmp(h, "tskforce", 8))
        return false;
    u32 count = le(h + 8);
    u64 tableBytes = u64(count) * 0x10c;
    if (!count || count > 200000 || 12 + tableBytes > fileSize)
        return false;
    vector<u8> table(static_cast<size_t>(tableBytes));
    if (!readExactAt(f, 12, table.data(), table.size()))
        return false;
    vector<pair<u64, u64>> ranges;
    ranges.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        const u8 *e = table.data() + size_t(i) * 0x10c;
        u32 off = le(e + 0x100), expanded = le(e + 0x104), stored = le(e + 0x108);
        u64 end = u64(off) + stored;
        if (!e[0] || off < 12 + tableBytes || end > fileSize || (!expanded != !stored))
            return false;
        if (stored)
            ranges.emplace_back(off, end);
        if (!visit(fixedString(e, 0x100), off, expanded, stored))
            return false;
    }
    sort(ranges.begin(), ranges.end());
    for (size_t i = 1; i < ranges.size(); ++i)
        if (ranges[i].first < ranges[i - 1].second)
            return false;
    return !ranges.empty();
}
inline bool mountTaskforceDat(FILE *f, u64 fileSize, MountedPack &out) {
    out.format = "Taskforce DAT";
    return visitTaskforceDat(f, fileSize, [&](string name, u32 off, u32, u32 stored) {
        out.entries.push_back({std::move(name), off, stored});
        return true;
    });
}
} // namespace ocha::pack
