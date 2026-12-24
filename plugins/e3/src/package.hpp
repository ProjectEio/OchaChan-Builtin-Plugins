#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Entertainment Executive Engine PackDat3, ArcFormats/EntExec/ArcCAB.cs.
// The packed length precedes the expanded length in each directory record.
inline bool readDirectory(FILE *f, u64 fileSize, MountedPack &out, vector<u32> *unpacked) {
    u8 h[12];
    if (fileSize < sizeof(h) || !readExactAt(f, 0, h, sizeof(h)) || memcmp(h, "PackDat3", 8))
        return false;
    u32 count = le(h + 8);
    u64 start = sizeof(h) + u64(count) * 0x10c;
    if (!count || count > 200000 || start > fileSize)
        return false;
    out.format = "E3 PackDat3";
    out.entries.reserve(count);
    u8 row[0x10c];
    for (u32 i = 0; i < count; ++i) {
        if (fread(row, 1, sizeof(row), f) != sizeof(row) || !row[0])
            return false;
        u64 offset = le(row + 0x100), length = le(row + 0x104);
        if (offset < start || !length || offset + length > fileSize)
            return false;
        if (unpacked)
            unpacked->push_back(le(row + 0x108));
        out.entries.push_back({fixedString(row, 0x100), offset, length});
    }
    return true;
}
inline bool mountE3PackDat(FILE *f, u64 fileSize, MountedPack &out) {
    return readDirectory(f, fileSize, out, nullptr);
}
} // namespace ocha::pack
