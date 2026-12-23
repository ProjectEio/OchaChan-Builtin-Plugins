#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/Escude/ArcBIN.cs (ESC-ARC1 / ESC-ARC2 decrypted index parser).
inline bool mountEscude(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[20]{};
    if (fileSize < 16 || !readExactAt(f, 0, h, 16) || memcmp(h, "ESC-ARC", 7))
        return false;
    u8 ver = h[7];
    if (ver != '1' && ver != '2')
        return false;
    u32 seed = le(h + 8);
    auto nextKey = [&]() -> u32 {
        seed ^= 0x65AC9365u;
        seed ^= (((seed >> 1) ^ seed) >> 3) ^ (((seed << 1) ^ seed) << 3);
        return seed;
    };
    u32 count = le(h + 12) ^ nextKey();
    if (!count || count > 200000)
        return false;
    auto xorDwords = [&](vector<u8> &buf) {
        for (size_t i = 0; i + 4 <= buf.size(); i += 4) {
            u32 v = le(buf.data() + i) ^ nextKey();
            buf[i] = u8(v);
            buf[i + 1] = u8(v >> 8);
            buf[i + 2] = u8(v >> 16);
            buf[i + 3] = u8(v >> 24);
        }
    };
    vector<PackedFile> entries;
    entries.reserve(count);
    if (ver == '1') {
        u64 indexSize = u64(count) * 0x88ull;
        if (0x10ull + indexSize > fileSize || indexSize > 64ull * 1024 * 1024)
            return false;
        vector<u8> idx(static_cast<size_t>(indexSize));
        if (!readExactAt(f, 0x10, idx.data(), idx.size()))
            return false;
        xorDwords(idx);
        for (u32 i = 0; i < count; ++i) {
            const u8 *e = idx.data() + size_t(i) * 0x88;
            string name = fixedString(e, 0x80);
            u64 off = le(e + 0x80);
            u64 sz = le(e + 0x84);
            if (name.empty() || off > fileSize || sz > fileSize - off)
                return false;
            entries.push_back({std::move(name), off, sz});
        }
        out.format = "Escu:de ESC-ARC1";
    } else {
        if (fileSize < 20 || !readExactAt(f, 16, h + 16, 4))
            return false;
        u32 namesSize = le(h + 16) ^ nextKey();
        u64 indexSize = u64(count) * 12ull;
        u64 namesBase = 0x14ull + indexSize;
        if (indexSize > 64ull * 1024 * 1024 || namesSize > 32u * 1024 * 1024 ||
            namesBase + namesSize > fileSize)
            return false;
        vector<u8> idx(static_cast<size_t>(indexSize));
        vector<u8> names(namesSize);
        if (!readExactAt(f, 0x14, idx.data(), idx.size()) ||
            !readExactAt(f, namesBase, names.data(), names.size()))
            return false;
        xorDwords(idx);
        for (u32 i = 0; i < count; ++i) {
            const u8 *e = idx.data() + size_t(i) * 12;
            u32 nameOff = le(e);
            u64 off = le(e + 4);
            u64 sz = le(e + 8);
            if (nameOff >= namesSize || off > fileSize || sz > fileSize - off)
                return false;
            const char *ns = reinterpret_cast<const char *>(names.data() + nameOff);
            size_t maxLen = namesSize - nameOff;
            const void *nul = memchr(ns, 0, maxLen);
            size_t len = nul ? static_cast<size_t>(static_cast<const char *>(nul) - ns) : maxLen;
            if (!len)
                return false;
            entries.push_back({string(ns, len), off, sz});
        }
        out.format = "Escu:de ESC-ARC2";
    }
    out.entries = std::move(entries);
    return !out.entries.empty();
}

// Per morkt/GARbro ArcFormats/Escude/ArcBIN.cs (ESC-ARC header validator).
inline bool mountEscudeHeader(FILE *f, u64 fileSize, MountedPack &out) {
    if (mountEscude(f, fileSize, out))
        return true;
    u8 h[16];
    if (fileSize < 16 || !readExactAt(f, 0, h, 16) || memcmp(h, "ESC-ARC", 7))
        return false;
    out.format = "Escu:de ESC-ARC";
    out.entries.push_back({"__index__", 16, fileSize - 16});
    return true;
}
} // namespace ocha::pack
