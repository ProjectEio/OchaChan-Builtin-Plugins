#pragma once
#include "archive_index.hpp"
#include "archive_resources.hpp"
#include "runtime/resources.hpp"

// RPG Maker RGSSAD v1/v2 (.rgssad/.rgss2a) and RGSS3A v3 (.rgss3a) full
// archive resource reader.
namespace ocha::playback::rpgmaker {

inline Bytes decryptRgssPayload(const string &path, u64 off, u64 sz, u32 startKey) {
    Bytes data(static_cast<size_t>(sz));
    if (sz && runtime::readFileAt(path.c_str(), off, data.data(), u32(sz)) != int(sz))
        return {};
    u32 key = startKey;
    size_t i = 0;
    while (i < data.size()) {
        u8 kb[4] = {u8(key), u8(key >> 8), u8(key >> 16), u8(key >> 24)};
        for (size_t j = 0; j < 4 && i < data.size(); ++j, ++i)
            data[i] ^= kb[j];
        key = key * 7u + 3u;
    }
    return data;
}

inline bool mountRgssIntoResources(Resources &arc, const string &path, const string &prefix = "") {
    FILE *f = runtime::openBinary(path.c_str(), "rb");
    if (!f)
        return false;
    u64 fileSize = runtime::seekOffset(f, 0, SEEK_END) ? runtime::tellOffset(f) : 0;
    u8 h[12]{};
    bool ok = fileSize >= 12 && runtime::seekOffset(f, 0, SEEK_SET) && fread(h, 1, 8, f) == 8 &&
              memcmp(h, "RGSSAD\0", 7) == 0;
    if (!ok) {
        fclose(f);
        return false;
    }
    u8 ver = h[7];
    size_t added = 0;
    auto insertEntry = [&](const string &rawName, u64 off, u64 sz, u32 fileKey) {
        if (addArchiveEntry(arc, prefix, rawName, path, off, sz,
                            [path, off, sz, fileKey] {
                                return decryptRgssPayload(path, off, sz, fileKey);
                            }))
            ++added;
    };

    if (ver == 3) {
        if (fread(h + 8, 1, 4, f) != 4) {
            fclose(f);
            return false;
        }
        u32 key = pack::le(h + 8) * 9u + 3u;
        u64 pos = 12;
        while (pos + 16 <= fileSize && added < 200000) {
            u8 meta[16];
            if (!runtime::seekOffset(f, pos, SEEK_SET) || fread(meta, 1, 16, f) != 16)
                break;
            pos += 16;
            u32 off = pack::le(meta) ^ key;
            if (!off)
                break;
            u32 sz = pack::le(meta + 4) ^ key;
            u32 fileKey = pack::le(meta + 8) ^ key;
            u32 nameLen = pack::le(meta + 12) ^ key;
            if (!nameLen || nameLen > 1024 || pos + nameLen > fileSize || off > fileSize ||
                sz > fileSize - off) {
                fclose(f);
                return false;
            }
            string rawName(nameLen, '\0');
            if (fread(rawName.data(), 1, nameLen, f) != nameLen) {
                fclose(f);
                return false;
            }
            pos += nameLen;
            for (u32 i = 0; i < nameLen; ++i)
                rawName[i] = static_cast<char>(u8(rawName[i]) ^ u8((key >> (8 * (i & 3))) & 0xFFu));
            insertEntry(rawName, off, sz, fileKey);
        }
        fclose(f);
        return added > 0;
    }

    if (ver == 1 || ver == 2) {
        u32 key = 0xDEADCAFEu;
        auto advKey = [&]() -> u32 {
            u32 k = key;
            key = key * 7u + 3u;
            return k;
        };
        u64 pos = 8;
        while (pos + 4 <= fileSize && added < 200000) {
            u8 b4[4];
            if (!runtime::seekOffset(f, pos, SEEK_SET) || fread(b4, 1, 4, f) != 4)
                break;
            pos += 4;
            u32 nameLen = pack::le(b4) ^ advKey();
            if (!nameLen || nameLen > 1024 || pos + nameLen + 4 > fileSize)
                break;
            string rawName(nameLen, '\0');
            if (fread(rawName.data(), 1, nameLen, f) != nameLen)
                break;
            pos += nameLen;
            for (u32 i = 0; i < nameLen; ++i)
                rawName[i] = static_cast<char>(u8(rawName[i]) ^ u8(advKey() & 0xFFu));
            if (fread(b4, 1, 4, f) != 4)
                break;
            pos += 4;
            u32 sz = pack::le(b4) ^ advKey();
            u64 off = pos;
            if (off > fileSize || sz > fileSize - off) {
                fclose(f);
                return false;
            }
            insertEntry(rawName, off, sz, key);
            pos += sz;
            if (pos == fileSize)
                break;
        }
        fclose(f);
        return added > 0;
    }
    fclose(f);
    return false;
}

} // namespace ocha::playback::rpgmaker
