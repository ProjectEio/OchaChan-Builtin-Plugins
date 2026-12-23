#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/NitroPlus/ArcNPA.cs (NPA\x01 archive layout).
inline bool mountNitroNpa(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[41];
    if (fileSize < 41 || !readExactAt(f, 0, h, 41) || memcmp(h, "NPA\x01", 4))
        return false;
    u32 totalCount = le(h + 17);
    u32 folderCount = le(h + 21);
    u32 fileCount = le(h + 25);
    u32 dirSize = le(h + 37);
    if (!totalCount || totalCount > 200000 || totalCount < folderCount + fileCount ||
        dirSize > 32u * 1024 * 1024 || 41ull + dirSize > fileSize)
        return false;
    vector<u8> dir(static_cast<size_t>(dirSize));
    if (!readExactAt(f, 41, dir.data(), dir.size()))
        return false;
    size_t pos = 0;
    u64 dataBase = 41ull + dirSize;
    out.format = "Nitroplus NPA";
    out.entries.reserve(fileCount);
    for (u32 i = 0; i < totalCount; ++i) {
        if (pos + 4 > dir.size())
            return false;
        u32 nameLen = le(dir.data() + pos);
        if (!nameLen || nameLen > 1024 || pos + 4 + nameLen + 17 > dir.size())
            return false;
        string name(reinterpret_cast<const char *>(dir.data() + pos + 4), nameLen);
        u8 kind = dir[pos + 4 + nameLen];
        const u8 *info = dir.data() + pos + 5 + nameLen;
        u64 off = dataBase + le(info + 4);
        u64 sz = le(info + 8);
        pos += 4 + nameLen + 17;
        if (kind == 1)
            continue; // directory entry
        if (off + sz > fileSize)
            return false;
        out.entries.push_back({std::move(name), off, sz});
    }
    return !out.entries.empty();
}
} // namespace ocha::pack
