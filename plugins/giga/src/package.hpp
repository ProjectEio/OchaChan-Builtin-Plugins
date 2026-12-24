#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// GXP v100 plain directory entries are relative to the 64-bit data base.
inline bool mountGigaGxp(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[0x30];
    if (fileSize < 0x30 || !readExactAt(f, 0, h, sizeof(h)) || memcmp(h, "GXP\0", 4))
        return false;
    u32 count = le(h + 0x18);
    u32 idxSize = le(h + 0x1C);
    u64 dataOff = le64(h + 0x28);
    if (!count || count > 200000 || idxSize < u64(count) * 0x20 || 0x30ull + idxSize > fileSize ||
        dataOff > fileSize || dataOff < 0x30ull + idxSize)
        return false;
    if (le(h + 4) != 100 || le(h + 8) != 0x10203040 || le(h + 20))
        return false;
    out.format = "GXP";
    if (idxSize > 32u << 20 || le64(h + 32) != fileSize - dataOff)
        return false;
    vector<u8> data(idxSize);
    if (!readExactAt(f, 48, data.data(), data.size()))
        return false;
    size_t p = 0;
    for (u32 i = 0; i < count; ++i) {
        if (idxSize - p < 32)
            return false;
        auto e = data.data() + p;
        u32 n = le(e), length = le(e + 12);
        u64 sz = le64(e + 4), rel = le64(e + 24);
        if (n < 32 || n > idxSize - p || !length || length > 1024 || length > (n - 32) / 2 ||
            rel > fileSize - dataOff || sz > fileSize - dataOff - rel)
            return false;
        string name;
        for (u32 j = 0; j < length; ++j) {
            unsigned ch = le16(e + 32 + 2 * j);
            if (!ch && j + 1 == length)
                break;
            if (!ch)
                return false;
            if (ch >= 0xd800 && ch <= 0xdbff) {
                if (++j >= length)
                    return false;
                auto next = le16(e + 32 + 2 * j);
                if (next < 0xdc00 || next > 0xdfff)
                    return false;
                ch = 0x10000 + ((ch - 0xd800) << 10) + (next - 0xdc00);
            } else if (ch >= 0xdc00 && ch <= 0xdfff)
                return false;
            if (ch < 128) {
                name += ch == '\\' ? '/' : char(ch);
                continue;
            }
            if (ch >= 0x10000) {
                name += char(0xf0 | (ch >> 18));
                name += char(0x80 | ((ch >> 12) & 63));
            } else if (ch >= 0x800)
                name += char(0xe0 | (ch >> 12));
            else
                name += char(0xc0 | (ch >> 6));
            if (ch >= 0x800)
                name += char(0x80 | ((ch >> 6) & 63));
            name += char(0x80 | (ch & 63));
        }
        if (name.empty() || name.size() > 1024)
            return false;
        out.entries.push_back({std::move(name), dataOff + rel, sz});
        p += n;
    }
    if (p != idxSize)
        return false;
    return true;
}
} // namespace ocha::pack
