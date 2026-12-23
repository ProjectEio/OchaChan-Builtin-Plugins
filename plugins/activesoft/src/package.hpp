#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/ActiveSoft/ArcADPACK.cs (ADPACK32 layout).
inline bool mountAdpack32(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[16];
    if (fileSize < 16 || !readExactAt(f, 0, h, 16) || memcmp(h, "ADPACK32", 8))
        return false;
    u32 rawCount = le(h + 12);
    if (rawCount <= 1 || rawCount > 200000)
        return false;
    u32 count = rawCount - 1;
    // Table has rawCount entries (last entry holds the end offset sentinel).
    u64 tableBytes = u64(rawCount) * 32ull;
    if (16ull + tableBytes > fileSize)
        return false;
    vector<u8> table(static_cast<size_t>(tableBytes));
    if (!readExactAt(f, 16, table.data(), table.size()))
        return false;
    out.format = "ActiveSoft ADPACK32";
    out.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        const u8 *e = table.data() + size_t(i) * 32;
        const u8 *next = table.data() + size_t(i + 1) * 32;
        u64 off = le(e + 0x1c);
        u64 endOff = le(next + 0x1c);
        if (!e[0] || endOff < off || endOff > fileSize || off < 16ull + tableBytes)
            return false;
        out.entries.push_back({fixedString(e, 0x18), off, endOff - off});
    }
    return true;
}

// A98SYS.PAK without ADPACK32 uses a 16-bit count and DOS 8.3 names.
// It has no signature, so the caller must also require the A98SYS filename.
inline bool mountA98Sys(FILE *f, u64 bytes, MountedPack &out) {
    u8 header[2];
    if (!readExactAt(f, 0, header, 2))
        return false;
    u32 count = le16(header);
    const auto start = 2 + 16 * count;
    if (count < 2 || start > bytes)
        return false;
    vector<u8> table(16 * count);
    if (!readExactAt(f, 2, table.data(), table.size()) || le(table.data() + 12) != start ||
        le(table.data() + table.size() - 4) != bytes)
        return false;
    auto field = [](const u8 *p, size_t n) {
        string s = fixedString(p, n);
        while (!s.empty() && s.back() == ' ')
            s.pop_back();
        return s;
    };
    for (u32 i = 0; i + 1 < count; i++) {
        auto row = table.data() + 16 * i;
        auto name = field(row, 8), ext = field(row + 8, 3);
        u32 off = le(row + 12), end = le(row + 28);
        if (name.empty() || off > end || end > bytes)
            return false;
        if (!ext.empty())
            name += "." + ext;
        out.entries.push_back({std::move(name), off, end - off});
    }
    out.format = "A98SYS";
    return true;
}
} // namespace ocha::pack
