#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Official Godot Engine PCK v1/v2 file index parser (res:// paths, offsets, sizes).
inline bool mountGodotPck(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[96]{};
    if (fileSize < 88 || !readExactAt(f, 0, h, 88) || memcmp(h, "GDPC", 4))
        return false;
    u32 fmtVer = le(h + 4);
    if (fmtVer != 1 && fmtVer != 2)
        return false;
    u64 pos = 84;
    u64 fileBase = 0;
    if (fmtVer == 2) {
        if (fileSize < 100 || !readExactAt(f, 0, h, 96))
            return false;
        fileBase = le64(h + 24);
        pos = 96;
    }
    u8 cntBuf[4];
    if (pos + 4 > fileSize || !readExactAt(f, pos, cntBuf, 4))
        return false;
    pos += 4;
    u32 count = le(cntBuf);
    if (!count || count > 200000)
        return false;
    vector<PackedFile> entries;
    entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        u8 lenBuf[4];
        if (pos + 4 > fileSize || !readExactAt(f, pos, lenBuf, 4))
            return false;
        pos += 4;
        u32 pathLen = le(lenBuf);
        if (!pathLen || pathLen > 4096 || pos + pathLen + 32 > fileSize)
            return false;
        string name(pathLen, '\0');
        if (!readExactAt(f, pos, name.data(), pathLen))
            return false;
        pos += pathLen;
        while (!name.empty() && name.back() == '\0')
            name.pop_back();
        if (name.starts_with("res://"))
            name.erase(0, 6);
        u8 meta[36]{};
        size_t metaLen = fmtVer == 2 ? 36 : 32;
        if (pos + metaLen > fileSize || !readExactAt(f, pos, meta, metaLen))
            return false;
        pos += metaLen;
        u64 off = fileBase + le64(meta);
        u64 sz = le64(meta + 8);
        if (name.empty() || off > fileSize || sz > fileSize - off)
            return false;
        entries.push_back({std::move(name), off, sz});
    }
    out.format = "Godot PCK v" + to_string(fmtVer);
    out.entries = std::move(entries);
    return !out.entries.empty();
}
} // namespace ocha::pack
