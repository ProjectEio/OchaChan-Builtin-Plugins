#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// RPG Maker RGSSAD v1/v2 (.rgssad/.rgss2a) and RGSS3A v3 (.rgss3a) decrypted index parser.
inline bool mountRpgMakerRgssad(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[12]{};
    if (fileSize < 12 || !readExactAt(f, 0, h, 8) || memcmp(h, "RGSSAD\0", 7))
        return false;
    u8 ver = h[7];
    vector<PackedFile> entries;
    if (ver == 3) {
        if (!readExactAt(f, 8, h + 8, 4))
            return false;
        u32 key = le(h + 8) * 9u + 3u;
        u64 pos = 12;
        while (pos + 16 <= fileSize && entries.size() < 200000) {
            u8 meta[16];
            if (!readExactAt(f, pos, meta, 16))
                return false;
            pos += 16;
            u32 off = le(meta) ^ key;
            if (!off)
                break;
            u32 sz = le(meta + 4) ^ key;
            u32 nameLen = le(meta + 12) ^ key;
            if (!nameLen || nameLen > 1024 || pos + nameLen > fileSize || off > fileSize ||
                sz > fileSize - off)
                return false;
            string name(nameLen, '\0');
            if (!readExactAt(f, pos, name.data(), nameLen))
                return false;
            pos += nameLen;
            for (u32 i = 0; i < nameLen; ++i)
                name[i] = static_cast<char>(u8(name[i]) ^ u8((key >> (8 * (i & 3))) & 0xFFu));
            entries.push_back({std::move(name), off, sz});
        }
        if (entries.empty())
            return false;
        out.format = "RGSS3A";
        out.entries = std::move(entries);
        return true;
    }
    if (ver == 1 || ver == 2) {
        u32 key = 0xDEADCAFEu;
        auto advKey = [&]() -> u32 {
            u32 k = key;
            key = key * 7u + 3u;
            return k;
        };
        u64 pos = 8;
        while (pos + 4 <= fileSize && entries.size() < 200000) {
            u8 b4[4];
            if (!readExactAt(f, pos, b4, 4))
                break;
            pos += 4;
            u32 nameLen = le(b4) ^ advKey();
            if (!nameLen || nameLen > 1024 || pos + nameLen + 4 > fileSize)
                return !entries.empty() ? (out.format = "RGSSAD", out.entries = std::move(entries), true) : false;
            string name(nameLen, '\0');
            if (!readExactAt(f, pos, name.data(), nameLen))
                return false;
            pos += nameLen;
            for (u32 i = 0; i < nameLen; ++i)
                name[i] = static_cast<char>(u8(name[i]) ^ u8(advKey() & 0xFFu));
            if (!readExactAt(f, pos, b4, 4))
                return false;
            pos += 4;
            u32 sz = le(b4) ^ advKey();
            u64 off = pos;
            if (off > fileSize || sz > fileSize - off)
                return false;
            entries.push_back({std::move(name), off, sz});
            pos += sz;
            if (pos == fileSize)
                break;
        }
        if (entries.empty())
            return false;
        out.format = "RGSSAD";
        out.entries = std::move(entries);
        return true;
    }
    return false;
}

// RPG Maker RGSSAD / RGSS2A / RGSS3A encrypted archive header validator.
inline bool mountRpgMakerRgssadHeader(FILE *f, u64 fileSize, MountedPack &out) {
    if (mountRpgMakerRgssad(f, fileSize, out))
        return true;
    u8 h[8];
    if (fileSize < 12 || !readExactAt(f, 0, h, 8) || memcmp(h, "RGSSAD\0", 7))
        return false;
    u8 ver = h[7];
    if (ver != 1 && ver != 3)
        return false;
    out.format = ver == 3 ? "RGSS3A" : "RGSSAD";
    out.entries.push_back({"__rgss__", 8, fileSize - 8});
    return true;
}
} // namespace ocha::pack
