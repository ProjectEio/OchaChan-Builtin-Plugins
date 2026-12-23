#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
inline bool mountBgi(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[16];
    if (fileSize < 16 || !readExactAt(f, 0, h, 16))
        return false;
    if (!memcmp(h, "BURIKO ARC20", 12)) {
        u32 count = le(h + 12);
        if (!count || count > 200000 || 16ull + u64(count) * 128ull > fileSize)
            return false;
        u64 dataStart = 16ull + u64(count) * 128ull;
        vector<u8> table(size_t(count) * 128);
        if (!readExactAt(f, 16, table.data(), table.size()))
            return false;
        out.format = "BURIKO ARC20";
        out.entries.reserve(count);
        for (u32 i = 0; i < count; ++i) {
            const u8 *e = table.data() + size_t(i) * 128;
            u64 off = dataStart + le(e + 96);
            u64 sz = le(e + 100);
            if (off + sz > fileSize)
                return false;
            out.entries.push_back({fixedString(e, 96), off, sz});
        }
        return true;
    }
    if (!memcmp(h, "PackFile    ", 12)) {
        u32 count = le(h + 12);
        if (!count || count > 200000 || 16ull + u64(count) * 32ull > fileSize)
            return false;
        u64 dataStart = 16ull + u64(count) * 32ull;
        vector<u8> table(size_t(count) * 32);
        if (!readExactAt(f, 16, table.data(), table.size()))
            return false;
        out.format = "BGI PackFile";
        out.entries.reserve(count);
        for (u32 i = 0; i < count; ++i) {
            const u8 *e = table.data() + size_t(i) * 32;
            u64 off = dataStart + le(e + 16);
            u64 sz = le(e + 20);
            if (off + sz > fileSize)
                return false;
            out.entries.push_back({fixedString(e, 16), off, sz});
        }
        return true;
    }
    return false;
}
} // namespace ocha::pack
