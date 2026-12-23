#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/Will/ArcWILL.cs (WillPlus ARC ext-table + 9/13-byte name parser).
inline bool mountAdvHdArc(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[4];
    if (fileSize < 16 || !readExactAt(f, 0, h, 4))
        return false;
    u32 extCount = le(h);
    if (!extCount || extCount > 0xFFu || 4ull + u64(extCount) * 12ull > fileSize)
        return false;
    vector<u8> extTbl(static_cast<size_t>(extCount) * 12);
    if (!readExactAt(f, 4, extTbl.data(), extTbl.size()))
        return false;
    struct ExtRec {
        string ext;
        u32 count;
        u32 dirOff;
    };
    vector<ExtRec> exts;
    exts.reserve(extCount);
    u64 extTblEnd = 4ull + extTbl.size();
    u32 total = 0;
    for (u32 i = 0; i < extCount; ++i) {
        const u8 *e = extTbl.data() + size_t(i) * 12;
        string ext = fixedString(e, 4);
        u32 cnt = le(e + 4);
        u32 dirOff = le(e + 8);
        if (!cnt || cnt > 0xFFFFu || cnt > 200000 - total || dirOff < extTblEnd || dirOff > fileSize)
            return false;
        total += cnt;
        exts.push_back({std::move(ext), cnt, dirOff});
    }
    for (size_t nameSize : {size_t(9), size_t(13)}) {
        size_t stride = nameSize + 8;
        vector<PackedFile> entries;
        bool ok = true;
        for (const auto &er : exts) {
            if (u64(er.dirOff) + u64(er.count) * stride > fileSize) {
                ok = false;
                break;
            }
            vector<u8> dirBuf(size_t(er.count) * stride);
            if (!readExactAt(f, er.dirOff, dirBuf.data(), dirBuf.size())) {
                ok = false;
                break;
            }
            for (u32 i = 0; i < er.count; ++i) {
                const u8 *e = dirBuf.data() + size_t(i) * stride;
                string name = fixedString(e, nameSize);
                u64 sz = le(e + nameSize);
                u64 off = le(e + nameSize + 4);
                if (name.empty() || !sz || off < extTblEnd || off > fileSize || sz > fileSize - off) {
                    ok = false;
                    break;
                }
                if (!er.ext.empty())
                    name += "." + er.ext;
                entries.push_back({std::move(name), off, sz});
            }
            if (!ok)
                break;
        }
        if (ok && !entries.empty()) {
            out.format = "WillPlus AdvHD ARC";
            out.entries = std::move(entries);
            return true;
        }
    }
    return false;
}

// WillPlus / AdvHD ARC header validator (count + indexSize).
inline bool mountAdvHdArcHeader(FILE *f, u64 fileSize, MountedPack &out) {
    if (mountAdvHdArc(f, fileSize, out))
        return true;
    u8 h[8];
    if (fileSize < 12 || !readExactAt(f, 0, h, 8))
        return false;
    u32 count = le(h);
    u32 idxSize = le(h + 4);
    if (!count || count > 200000 || !idxSize || 8ull + idxSize > fileSize)
        return false;
    out.format = "WillPlus AdvHD ARC";
    out.entries.push_back({"__arc__", 8, idxSize});
    return true;
}
} // namespace ocha::pack
