#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/Qlie/ArcQLIE.cs (FilePackVerX.Y trailer at EOF - 0x1C).
inline bool mountQlie(FILE *f, u64 fileSize, MountedPack &out) {
    if (fileSize <= 0x1c)
        return false;
    u8 trailer[0x1c];
    if (!readExactAt(f, fileSize - 0x1c, trailer, sizeof(trailer)))
        return false;
    if (memcmp(trailer, "FilePackVer", 11) || trailer[0x0c] != '.')
        return false;
    u32 count = le(trailer + 0x10);
    u64 indexOff = le64(trailer + 0x14);
    if (!count || count > 200000 || indexOff >= fileSize - 0x1c)
        return false;
    u64 avail = fileSize - 0x1c - indexOff;
    if (avail > 32ull * 1024 * 1024)
        return false;
    vector<u8> idx(static_cast<size_t>(avail));
    if (!readExactAt(f, indexOff, idx.data(), idx.size()))
        return false;
    size_t pos = 0;
    out.format = string("QLIE ") + string(reinterpret_cast<const char *>(trailer), 14);
    out.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        if (pos + 2 > idx.size())
            return false;
        unsigned nameLen = le16(idx.data() + pos);
        pos += 2;
        if (!nameLen || pos + nameLen + 28 > idx.size())
            return false;
        string name(reinterpret_cast<const char *>(idx.data() + pos), nameLen);
        pos += nameLen;
        u64 off = le64(idx.data() + pos);
        u64 sz = le(idx.data() + pos + 8);
        pos += 28; // offset(8) + size(4) + unpacked(4) + packedFlag(4) + crypt(4) + hash(4)
        if (off + sz > fileSize)
            return false;
        out.entries.push_back({std::move(name), off, sz});
    }
    return true;
}
} // namespace ocha::pack
