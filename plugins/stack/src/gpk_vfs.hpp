#pragma once
#include "archive_index.hpp"
#include "archive_resources.hpp"
#include "inflate_zlib.hpp"
#include "runtime/resources.hpp"

// Stack GPK archive full index parser (STKFile0PIDX + byte-string XOR + zlib puff + UTF-16LE names).
// Verified against morkt/GARbro ArcFormats/Stack/ArcGPK.cs.
namespace ocha::playback::stack {

inline bool mountGpkWithKey(Resources &arc, const string &path, const Bytes &key,
                            const string &prefix = "") {
    if (key.empty())
        return false;
    FILE *f = runtime::openBinary(path.c_str(), "rb");
    if (!f)
        return false;
    u64 fileSize = runtime::seekOffset(f, 0, SEEK_END) ? runtime::tellOffset(f) : 0;
    u8 tail[32];
    bool ok = fileSize > 32 && runtime::seekOffset(f, fileSize - 32, SEEK_SET) &&
              fread(tail, 1, 32, f) == 32;
    if (!ok || memcmp(tail, "STKFile0PIDX", 12) || memcmp(tail + 16, "STKFile0PACKFILE", 16)) {
        fclose(f);
        return false;
    }
    u32 idxSize = pack::le(tail + 12);
    u64 idxEnd = fileSize - 32;
    if (idxSize < 10 || idxSize > idxEnd || idxSize > (32u << 20)) {
        fclose(f);
        return false;
    }
    Bytes enc(idxSize);
    ok = runtime::seekOffset(f, idxEnd - idxSize, SEEK_SET) && fread(enc.data(), 1, idxSize, f) == idxSize;
    fclose(f);
    if (!ok)
        return false;
    for (size_t i = 0; i < enc.size(); ++i)
        enc[i] ^= key[i % key.size()];
    // Skip 4-byte header before zlib stream.
    Bytes raw;
    if (!codec::inflateZlib(enc.data() + 4, enc.size() - 4, raw))
        return false;
    size_t pos = 0, added = 0;
    while (pos + 2 <= raw.size() && arc.files.size() < 200000) {
        size_t nameBytes = size_t(pack::le16(raw.data() + pos)) * 2;
        pos += 2;
        if (!nameBytes)
            break;
        if (pos + nameBytes + 23 > raw.size())
            return false;
        string name;
        name.reserve(nameBytes / 2);
        for (size_t k = 0; k < nameBytes; k += 2) {
            unsigned ch = pack::le16(raw.data() + pos + k);
            if (ch < 0x80)
                name.push_back(static_cast<char>(ch));
            else if (ch < 0x800) {
                name.push_back(static_cast<char>(0xC0 | (ch >> 6)));
                name.push_back(static_cast<char>(0x80 | (ch & 0x3F)));
            } else {
                name.push_back(static_cast<char>(0xE0 | (ch >> 12)));
                name.push_back(static_cast<char>(0x80 | ((ch >> 6) & 0x3F)));
                name.push_back(static_cast<char>(0x80 | (ch & 0x3F)));
            }
        }
        pos += nameBytes;
        pos += 6; // int32 + int16
        u64 off = pack::le(raw.data() + pos);
        u64 sz = pack::le(raw.data() + pos + 4);
        pos += 8;
        pos += 8; // int32 + unpackedSize(4)
        u8 hdrLen = raw[pos++];
        if (pos + hdrLen > raw.size())
            return false;
        pos += hdrLen;
        if (off > fileSize || sz > fileSize - off || off > UINT32_MAX || sz > UINT32_MAX)
            return false;
        if (addArchiveEntry(arc, prefix, name, path, off, sz))
            ++added;
    }
    return added > 0;
}

} // namespace ocha::playback::stack
