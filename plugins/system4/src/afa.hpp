#pragma once
#include "archive_index.hpp"
#include "archive_resources.hpp"
#include "inflate_zlib.hpp"
#include "runtime/resources.hpp"

// AliceSoft System 4 AFA v1/v2 full archive index parser (zlib INFO table via puff)
// and AFF\0 prefix XOR decryptor (verified against morkt/GARbro ArcAFA.cs).
namespace ocha::playback::system4 {

inline bool mountAfaZlib(const string &path, Resources &arc, const string &prefix = "") {
    FILE *f = runtime::openBinary(path.c_str(), "rb");
    if (!f)
        return false;
    u64 fileSize = runtime::seekOffset(f, 0, SEEK_END) ? runtime::tellOffset(f) : 0;
    u8 h[44]{};
    bool ok = fileSize >= 44 && runtime::seekOffset(f, 0, SEEK_SET) && fread(h, 1, 44, f) == 44;
    if (!ok || memcmp(h, "AFAH", 4) || memcmp(h + 8, "AlicArch", 8) ||
        memcmp(h + 0x1C, "INFO", 4)) {
        fclose(f);
        return false;
    }
    u32 version = pack::le(h + 0x10);
    u64 baseOff = pack::le(h + 0x18);
    u32 packedSz = pack::le(h + 0x20);
    u32 unpackedSz = pack::le(h + 0x24);
    u32 count = pack::le(h + 0x28);
    if (!count || count > 200000 || packedSz < 6 || !unpackedSz || unpackedSz > (32u << 20) ||
        baseOff > fileSize || 0x2Cull + packedSz > fileSize) {
        fclose(f);
        return false;
    }
    Bytes comp(packedSz);
    ok = runtime::seekOffset(f, 0x2C, SEEK_SET) && fread(comp.data(), 1, packedSz, f) == packedSz;
    fclose(f);
    if (!ok)
        return false;
    Bytes idx;
    if (!codec::inflateZlib(comp, idx, unpackedSz))
        return false;
    static constexpr u8 affKey[16] = {0xC8, 0xBB, 0x8F, 0xB7, 0xED, 0x43, 0x99, 0x4A,
                                      0xA2, 0x7E, 0x5B, 0xB0, 0x68, 0x18, 0xF8, 0x88};
    size_t pos = 0;
    size_t added = 0;
    size_t padFields = version < 2 ? 3 : 2;
    for (u32 i = 0; i < count; ++i) {
        if (arc.files.size() >= 200000 || pos + 8 > idx.size())
            return false;
        u32 nameLen = pack::le(idx.data() + pos);
        u32 indexStep = pack::le(idx.data() + pos + 4);
        pos += 8;
        if (!nameLen || nameLen > indexStep || indexStep > idx.size() - pos)
            return false;
        string rawName(reinterpret_cast<const char *>(idx.data() + pos), nameLen);
        pos += indexStep;
        size_t metaBytes = (padFields + 2) * 4;
        if (pos + metaBytes > idx.size())
            return false;
        pos += padFields * 4;
        u64 off = baseOff + pack::le(idx.data() + pos);
        u64 sz = pack::le(idx.data() + pos + 4);
        pos += 8;
        if (off > fileSize || sz > fileSize - off || off > UINT32_MAX || sz > UINT32_MAX)
            return false;
        if (addArchiveEntry(arc, prefix, rawName, path, off, sz, [path, off, sz] {
                Bytes data(static_cast<size_t>(sz));
                if (sz && runtime::readFileAt(path.c_str(), off, data.data(), u32(sz)) != int(sz))
                    return Bytes{};
                if (data.size() > 0x10 && !memcmp(data.data(), "AFF\0", 4)) {
                    Bytes plain(data.begin() + 0x10, data.end());
                    size_t encLen = (std::min)(size_t(0x40), plain.size());
                    for (size_t k = 0; k < encLen; ++k)
                        plain[k] ^= affKey[k & 0xF];
                    return plain;
                }
                return data;
            }))
            ++added;
    }
    return added > 0;
}

} // namespace ocha::playback::system4
