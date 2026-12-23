#pragma once
#include "archive_index.hpp"
#include "blowfish.hpp"
#include "inflate_zlib.hpp"
#include "runtime/resources.hpp"

// Tanuki Soft TArc 1.00 / 1.10 full archive decryptor & parser:
// - Blowfish-LE ECB with universal key "TLibArchiveData"
// - zlib inflate via unmodified Mark Adler puff (RFC 1951 inflate)
// - Bucket table + 64-bit hash entry table (verified against GARbro ArcTAC.cs
//   and vn-tools/arc_unpacker tac_archive_decoder.cc).
namespace ocha::playback::tanuki {

struct TacEntry {
    u64 hash = 0;
    u64 offset = 0;
    u64 size = 0;
    u32 unpackedSize = 0;
    bool packed = false;
};

inline bool parseTacArchive(const string &path, vector<TacEntry> &outEntries) {
    outEntries.clear();
    FILE *f = runtime::openBinary(path.c_str(), "rb");
    if (!f)
        return false;
    u64 fileSize = runtime::seekOffset(f, 0, SEEK_END) ? runtime::tellOffset(f) : 0;
    u8 h[0x2C]{};
    if (fileSize < 0x24 || !runtime::seekOffset(f, 0, SEEK_SET) || fread(h, 1, 0x24, f) != 0x24) {
        fclose(f);
        return false;
    }
    int ver = 0;
    if (!memcmp(h, "TArc1.00", 8))
        ver = 100;
    else if (!memcmp(h, "TArc1.10", 8))
        ver = 110;
    else {
        fclose(f);
        return false;
    }
    u32 count = pack::le(h + 0x14);
    u32 bucketCount = pack::le(h + 0x18);
    u32 idxSize = pack::le(h + 0x1C);
    u64 idxOff = ver >= 110 ? 0x2Cull : 0x24ull;
    if (!count || count > 200000 || bucketCount > 200000 || idxSize < 6 || idxSize > (32u << 20) ||
        idxOff + idxSize > fileSize) {
        fclose(f);
        return false;
    }
    u64 baseOff = idxOff + idxSize;
    Bytes enc(idxSize);
    bool ok = runtime::seekOffset(f, idxOff, SEEK_SET) && fread(enc.data(), 1, idxSize, f) == idxSize;
    fclose(f);
    if (!ok)
        return false;
    static constexpr u8 kTacKey[] = "TLibArchiveData";
    crypto::Blowfish bf(kTacKey, sizeof(kTacKey) - 1);
    bf.decryptLE(enc.data(), enc.size() & ~size_t(7));
    Bytes raw;
    if (!codec::inflateZlib(enc, raw))
        return false;
    u64 need = u64(bucketCount) * 8ull + u64(count) * 24ull;
    if (raw.size() < need)
        return false;
    struct Bucket {
        uint16_t hash;
        uint16_t count;
        u32 index;
    };
    vector<Bucket> buckets;
    buckets.reserve(bucketCount);
    size_t pos = 0;
    for (u32 i = 0; i < bucketCount; ++i) {
        buckets.push_back({static_cast<uint16_t>(pack::le16(raw.data() + pos)),
                           static_cast<uint16_t>(pack::le16(raw.data() + pos + 2)),
                           pack::le(raw.data() + pos + 4)});
        pos += 8;
    }
    vector<TacEntry> entries;
    entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        TacEntry e;
        e.hash = pack::le64(raw.data() + pos);
        e.packed = pack::le(raw.data() + pos + 8) != 0;
        e.unpackedSize = pack::le(raw.data() + pos + 12);
        e.offset = baseOff + pack::le(raw.data() + pos + 16);
        e.size = pack::le(raw.data() + pos + 20);
        pos += 24;
        if (e.offset > fileSize || e.size > fileSize - e.offset)
            return false;
        entries.push_back(e);
    }
    for (const auto &b : buckets) {
        for (u32 i = 0; i < b.count; ++i) {
            if (u64(b.index) + i < entries.size())
                entries[b.index + i].hash = (entries[b.index + i].hash << 16) | b.hash;
        }
    }
    outEntries = std::move(entries);
    return !outEntries.empty();
}

} // namespace ocha::playback::tanuki
