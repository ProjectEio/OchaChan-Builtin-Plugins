#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/EmonEngine/ArcEME.cs (RREDATA trailer decryption + entry parser).
struct EmeRecord {
    u32 window, initial, type, plain;
};
inline bool readEmonEme(FILE *f, u64 fileSize, MountedPack &out, vector<EmeRecord> *records) {
    if (fileSize < 8 + 40 + 4)
        return false;
    u8 h[8], tail[4];
    if (!readExactAt(f, 0, h, 8) || memcmp(h, "RREDATA ", 8))
        return false;
    if (!readExactAt(f, fileSize - 4, tail, 4))
        return false;
    u32 count = le(tail);
    u64 idxSize = u64(count) * 0x60ull;
    if (!count || count > 200000 || 8ull + 40ull + idxSize + 4ull > fileSize ||
        idxSize > 64ull * 1024 * 1024)
        return false;
    u64 idxOff = fileSize - 4 - idxSize;
    u8 routine[40];
    if (!readExactAt(f, idxOff - 40, routine, 40))
        return false;
    // The native player supports plain record tables and script headers only.
    if (records) {
        if (count > 10000)
            return false;
        for (auto v : routine)
            if (v)
                return false;
    }
    vector<u8> idx(static_cast<size_t>(idxSize));
    if (!readExactAt(f, idxOff, idx.data(), idx.size()))
        return false;
    auto decryptEntry = [&](u8 *buf, size_t len) {
        size_t len32 = len / 4;
        size_t keyIdx = 40;
        for (int i = 7; i >= 0; --i) {
            keyIdx -= 4;
            u32 key = le(routine + keyIdx);
            auto put32 = [&](size_t j, u32 v) {
                buf[j * 4] = u8(v);
                buf[j * 4 + 1] = u8(v >> 8);
                buf[j * 4 + 2] = u8(v >> 16);
                buf[j * 4 + 3] = u8(v >> 24);
            };
            switch (routine[i]) {
            case 1:
                for (size_t j = 0; j < len32; ++j)
                    put32(j, le(buf + j * 4) ^ key);
                break;
            case 2:
                for (size_t j = 0; j < len32; ++j) {
                    u32 v = le(buf + j * 4);
                    put32(j, v ^ key);
                    key = v;
                }
                break;
            case 4:
                for (size_t j = 0; j < len32; ++j) {
                    u32 val = le(buf + j * 4);
                    u32 shift = 0, result = 0;
                    for (int b = 0; b < 32; ++b) {
                        shift += key;
                        result |= ((val >> b) & 1u) << (shift & 31u);
                    }
                    put32(j, result);
                }
                break;
            case 8: {
                vector<u8> table(len);
                u64 x = 0;
                for (size_t p = 0; p < len; ++p) {
                    x = (x + key) % len;
                    table[static_cast<size_t>(x)] = buf[p];
                }
                memcpy(buf, table.data(), len);
                break;
            }
            default:
                break;
            }
        }
    };
    vector<PackedFile> entries;
    entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        u8 *e = idx.data() + size_t(i) * 0x60;
        decryptEntry(e, 0x60);
        string name = fixedString(e, 0x40);
        u64 sz = le(e + 0x4C);
        u64 off = le(e + 0x54);
        if (name.empty() || off > fileSize || sz > fileSize - off)
            return false;
        if (records)
            records->push_back({le16(e + 0x40), le16(e + 0x42), le(e + 0x48), le(e + 0x50)});
        entries.push_back({std::move(name), off, sz});
    }
    out.format = "Emon RREDATA";
    out.entries = std::move(entries);
    return !out.entries.empty();
}

inline bool mountEmonEme(FILE *f, u64 fileSize, MountedPack &out) {
    return readEmonEme(f, fileSize, out, nullptr);
}

// Per morkt/GARbro ArcFormats/EmonEngine/ArcEME.cs (RREDATA trailer index bounds).
inline bool mountEmonEmeHeader(FILE *f, u64 fileSize, MountedPack &out) {
    if (mountEmonEme(f, fileSize, out))
        return true;
    if (fileSize < 8 + 40 + 4)
        return false;
    u8 h[8], tail[4];
    if (!readExactAt(f, 0, h, 8) || memcmp(h, "RREDATA ", 8))
        return false;
    if (!readExactAt(f, fileSize - 4, tail, 4))
        return false;
    u32 count = le(tail);
    u64 idxSize = u64(count) * 0x60ull;
    if (!count || count > 200000 || 8ull + 40ull + idxSize + 4ull > fileSize)
        return false;
    out.format = "Emon RREDATA";
    out.entries.push_back({"__index__", fileSize - 4 - idxSize, idxSize});
    return true;
}
} // namespace ocha::pack
