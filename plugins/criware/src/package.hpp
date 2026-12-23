#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
inline bool mountAfs(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[8];
    if (fileSize < 8 || !readExactAt(f, 0, h, 8))
        return false;
    if (!memcmp(h, "AFS\0", 4)) {
        u32 count = le(h + 4);
        if (!count || count > 200000 || 8ull + u64(count) * 8ull > fileSize)
            return false;
        vector<u8> table(size_t(count) * 8);
        if (!readExactAt(f, 8, table.data(), table.size()))
            return false;
        out.format = "CRI AFS";
        out.entries.reserve(count);
        for (u32 i = 0; i < count; ++i) {
            u64 off = le(table.data() + size_t(i) * 8);
            u64 sz = le(table.data() + size_t(i) * 8 + 4);
            if (off + sz > fileSize)
                return false;
            out.entries.push_back({"entry_" + to_string(i), off, sz});
        }
        return true;
    }
    if (!memcmp(h, "AFS2", 4) && fileSize >= 16) {
        u8 ext[8];
        if (!readExactAt(f, 8, ext, 8))
            return false;
        u8 offSize = h[6];
        u8 idSize = h[5];
        u32 count = le(ext);
        if (!count || count > 200000 || (offSize != 2 && offSize != 4) ||
            (idSize != 2 && idSize != 4))
            return false;
        u64 tblOff = 16ull + u64(count) * idSize;
        u64 offBytes = u64(count + 1) * offSize;
        if (tblOff + offBytes > fileSize)
            return false;
        vector<u8> offs(static_cast<size_t>(offBytes));
        if (!readExactAt(f, tblOff, offs.data(), offs.size()))
            return false;
        auto readOff = [&](u32 i) -> u64 {
            return offSize == 4 ? le(offs.data() + size_t(i) * 4)
                                : le16(offs.data() + size_t(i) * 2);
        };
        out.format = "CRI AFS2";
        out.entries.reserve(count);
        for (u32 i = 0; i < count; ++i) {
            u64 off = readOff(i);
            u64 next = readOff(i + 1);
            if (next < off || next > fileSize)
                return false;
            out.entries.push_back({"track_" + to_string(i), off, next - off});
        }
        return true;
    }
    return false;
}
} // namespace ocha::pack
