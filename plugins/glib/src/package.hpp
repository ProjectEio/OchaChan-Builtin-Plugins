#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/GLib/ArcG.cs (GML_ARC\0 XOR-0xFF + LZSS index parser).
inline bool mountGlibG(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[0x14];
    if (fileSize < 0x14 || !readExactAt(f, 0, h, sizeof(h)) || memcmp(h, "GML_ARC\0", 8))
        return false;
    u32 dataOff = le(h + 8);
    u32 unpackedSz = le(h + 0x0c);
    u32 packedSz = le(h + 0x10);
    if (!packedSz || !unpackedSz || unpackedSz > (32u << 20) || dataOff > fileSize ||
        0x14ull + packedSz > fileSize)
        return false;
    vector<u8> packed(packedSz);
    if (!readExactAt(f, 0x14, packed.data(), packed.size()))
        return false;
    for (auto &b : packed)
        b ^= 0xFF;
    vector<u8> idx(unpackedSz);
    // LZSS unpack per ArcG.cs (inverted length nibble: (~hi & 0xF) + 3).
    u8 frame[0x1000]{};
    size_t framePos = 0xFEE, src = 0, dst = 0;
    u32 ctl = 2;
    while (dst < idx.size()) {
        ctl >>= 1;
        if (ctl == 1) {
            if (src >= packed.size()) break;
            ctl = u32(packed[src++]) | 0x100u;
        }
        if (ctl & 1) {
            if (src >= packed.size()) break;
            u8 b = packed[src++];
            idx[dst++] = frame[framePos++ & 0xFFFu] = b;
        } else {
            if (src + 2 > packed.size()) break;
            u8 lo = packed[src++];
            u8 hi = packed[src++];
            size_t off = (size_t(hi & 0xF0u) << 4) | lo;
            size_t count = size_t((~hi & 0xFu) + 3u);
            if (count > idx.size() - dst) count = idx.size() - dst;
            while (count--) {
                u8 v = frame[off++ & 0xFFFu];
                frame[framePos++ & 0xFFFu] = v;
                idx[dst++] = v;
            }
        }
    }
    if (dst < 260)
        return false;
    size_t pos = 256; // skip 256-byte substitution key
    u32 count = le(idx.data() + pos);
    pos += 4;
    if (!count || count > 200000)
        return false;
    vector<PackedFile> entries;
    entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        if (pos + 4 > dst) return false;
        u32 nameLen = le(idx.data() + pos);
        pos += 4;
        if (!nameLen || nameLen > 1024 || pos + nameLen + 12 > dst)
            return false;
        string name = fixedString(idx.data() + pos, nameLen);
        pos += nameLen;
        u64 off = u64(dataOff) + le(idx.data() + pos);
        u64 sz = le(idx.data() + pos + 4);
        pos += 12; // offset(4) + size(4) + header(4)
        if (name.empty() || off > fileSize || sz > fileSize - off)
            return false;
        entries.push_back({std::move(name), off, sz});
    }
    out.format = "GLib GML_ARC";
    out.entries = std::move(entries);
    return !out.entries.empty();
}

// Per morkt/GARbro ArcFormats/GLib/ArcG.cs (GML_ARC\0 header validator).
inline bool mountGlibGHeader(FILE *f, u64 fileSize, MountedPack &out) {
    if (mountGlibG(f, fileSize, out))
        return true;
    u8 h[0x14];
    if (fileSize < 0x14 || !readExactAt(f, 0, h, sizeof(h)) || memcmp(h, "GML_ARC\0", 8))
        return false;
    u32 dataOff = le(h + 8);
    u32 packedSz = le(h + 0x10);
    if (!packedSz || dataOff > fileSize || 0x14ull + packedSz > fileSize)
        return false;
    out.format = "GLib GML_ARC";
    out.entries.push_back({"__index__", 0x14, packedSz});
    return true;
}
} // namespace ocha::pack
