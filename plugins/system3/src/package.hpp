#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/AliceSoft/ArcALD.cs (full System 3.x ALD volume parser).
inline bool mountSystem3Ald(FILE *f, u64 fileSize, MountedPack &out) {
    if (fileSize < 512)
        return false;
    u8 foot[0x10];
    if (!readExactAt(f, fileSize - 0x10, foot, 0x10))
        return false;
    u32 version = le(foot);
    if ((version != 0x014C4Eu && version != 0x012020u) || le(foot + 4) != 0x10u)
        return false;
    unsigned count = le16(foot + 9);
    if (!count || count > 65535)
        return false;
    u8 hdr[4]{};
    if (!readExactAt(f, 0, hdr, 3))
        return false;
    u64 indexLen = u64(hdr[0] | (u32(hdr[1]) << 8) | (u32(hdr[2]) << 16)) << 8;
    if (!indexLen || indexLen > fileSize || 3ull + u64(count) * 3ull > indexLen)
        return false;
    vector<u8> ptrs(size_t(count) * 3);
    if (!readExactAt(f, 3, ptrs.data(), ptrs.size()))
        return false;
    vector<PackedFile> entries;
    entries.reserve(count);
    for (unsigned i = 0; i < count; ++i) {
        const u8 *p = ptrs.data() + size_t(i) * 3;
        u64 off = u64(p[0] | (u32(p[1]) << 8) | (u32(p[2]) << 16)) << 8;
        if (!off)
            break;
        if (off + 0x10 > fileSize)
            return false;
        u8 eh[0x10];
        if (!readExactAt(f, off, eh, 0x10))
            return false;
        u32 hdrSize = le(eh);
        u64 sz = le(eh + 4);
        if (hdrSize <= 0x10 || hdrSize > 4096 || off + hdrSize > fileSize ||
            sz > fileSize - (off + hdrSize))
            return false;
        string nameBuf(hdrSize - 0x10, '\0');
        if (!readExactAt(f, off + 0x10, nameBuf.data(), nameBuf.size()))
            return false;
        string name = fixedString(reinterpret_cast<const u8 *>(nameBuf.data()), nameBuf.size());
        if (name.empty())
            return false;
        entries.push_back({std::move(name), off + hdrSize, sz});
    }
    if (entries.empty())
        return false;
    out.format = "AliceSoft ALD";
    out.entries = std::move(entries);
    return true;
}

// AliceSoft System 3.x ALD volume header validator (256-byte sector pointer table).
inline bool mountSystem3AldHeader(FILE *f, u64 fileSize, MountedPack &out) {
    if (mountSystem3Ald(f, fileSize, out))
        return true;
    if (fileSize < 512)
        return false;
    u8 h[6];
    if (!readExactAt(f, 0, h, 6))
        return false;
    u32 sector1 = u32(h[0]) | (u32(h[1]) << 8) | (u32(h[2]) << 16);
    if (!sector1 || u64(sector1) * 256ull >= fileSize)
        return false;
    out.format = "AliceSoft ALD";
    out.entries.push_back({"__ald__", u64(sector1) * 256ull, fileSize - u64(sector1) * 256ull});
    return true;
}
} // namespace ocha::pack
