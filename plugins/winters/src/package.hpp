#pragma once
#include "archive_index.hpp"
#include <algorithm>

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/Winters/ArcIFP.cs (IAGS_IFP_01 archive layout).
inline bool mountWintersIfp(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[0x20];
    if (fileSize < 0x20 || !readExactAt(f, 0, h, sizeof(h)))
        return false;
    if (memcmp(h, "IAGS_IFP_01     ", 16) || le(h + 0x10) != 1)
        return false;
    u32 raw = le(h + 0x18);
    if (raw < 0x20 || raw % 0x10 != 0)
        return false;
    u32 count = raw / 0x10 - 1;
    if (!count || count > 200000 || 0x20ull + u64(count) * 0x10ull > fileSize)
        return false;
    vector<u8> table(static_cast<size_t>(count) * 0x10);
    if (!readExactAt(f, 0x20, table.data(), table.size()))
        return false;
    out.format = "Winters IFP";
    u32 scripts = 0;
    vector<std::pair<u64, u64>> ranges;
    ranges.reserve(count);
    out.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        const u8 *e = table.data() + size_t(i) * 0x10;
        unsigned type = le16(e), maskType = le16(e + 2);
        if (!type) {
            if (maskType || le(e + 8) || le(e + 12))
                return false;
            continue;
        }
        u64 off = le(e + 4);
        u64 sz = le(e + 8);
        u64 mask = le(e + 12);
        if (!sz || (mask ? maskType != 11 || type < 11 || type > 13 : maskType != 0))
            return false;
        if (off < 0x20ull + u64(count) * 0x10ull || off + sz + mask > fileSize)
            return false;
        ranges.emplace_back(off, off + sz + mask);
        auto name = "entry_" + to_string(i);
        const char *suffix = type == 11     ? ".bmp"
                             : type == 12   ? ".png"
                             : type == 13   ? ".jpg"
                             : type == 0x15 ? ".isd"
                                            : "";
        if (type == 0x15)
            ++scripts;
        out.entries.push_back({name + suffix, off, sz});
        if (maskType == 11 && mask)
            out.entries.push_back({name + "M.bmp", off + sz, mask});
    }
    std::sort(ranges.begin(), ranges.end());
    for (size_t i = 1; i < ranges.size(); ++i)
        if (ranges[i].first < ranges[i - 1].second)
            return false;
    if (scripts)
        out.format += "（" + to_string(scripts) + " 个 ISD 脚本）";
    return !out.entries.empty();
}
} // namespace ocha::pack
