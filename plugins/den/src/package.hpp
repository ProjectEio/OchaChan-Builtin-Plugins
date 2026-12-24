#pragma once
#include "archive_index.hpp"
#include "inflate_zlib.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/DenSDK/ArcDAF.cs (DAF1 archive layout).
struct DenMember {
    u32 length, method;
};
inline bool readDenDaf1(FILE *f, u64 fileSize, MountedPack &out, vector<DenMember> *info) {
    u8 h[0x18];
    if (fileSize < 0x18 || !readExactAt(f, 0, h, sizeof(h)) || memcmp(h, "DAF1", 4))
        return false;
    u64 indexOff = le(h + 4);
    u32 count = le(h + 8);
    u64 dataOff = le(h + 0x10);
    if (!count || count > 200000 || indexOff < 0x18 || indexOff >= fileSize ||
        dataOff <= indexOff || dataOff > fileSize)
        return false;
    u64 idxBytes = dataOff - indexOff;
    if (idxBytes > 32ull * 1024 * 1024)
        return false;
    vector<u8> idx(static_cast<size_t>(idxBytes));
    if (!readExactAt(f, indexOff, idx.data(), idx.size()))
        return false;
    size_t pos = 0;
    out.format = "DenSDK DAF1";
    out.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        if (pos + 0x18 > idx.size())
            return false;
        u32 entrySize = le(idx.data() + pos);
        if (entrySize <= 0x18 || pos + entrySize > idx.size())
            return false;
        u64 off = le(idx.data() + pos + 4);
        u64 sz = le(idx.data() + pos + 8);
        if (!idx[pos + 0x18] || off < dataOff || off + sz > fileSize || entrySize > 0x1018)
            return false;
        out.entries.push_back({fixedString(idx.data() + pos + 0x18, entrySize - 0x18), off, sz});
        if (info)
            info->push_back({le(idx.data() + pos + 12), le(idx.data() + pos + 20)});
        pos += entrySize;
    }
    return true;
}

// In DAF2 the four high-order-to-low-order bytes at stride 5 describe
// the integer representation in the header and in each directory record.
// The compression method and member bytes do not use that representation.
inline bool readDen(FILE *f, u64 fileSize, MountedPack &out, vector<DenMember> *info) {
    u8 h[48];
    if (!readExactAt(f, 0, h, 4))
        return false;
    if (!memcmp(h, "DAF1", 4))
        return readDenDaf1(f, fileSize, out, info);
    if (memcmp(h, "DAF2", 4) || !readExactAt(f, 4, h + 4, sizeof(h) - 4))
        return false;
    u32 mask = u32(h[32]) << 24 | u32(h[37]) << 16 | u32(h[42]) << 8 | h[47];
    auto field = [=](const u8 *p) { return le(p) ^ mask; };
    auto count = field(h + 8), stored = field(h + 16), size = field(h + 20), method = le(h + 24);
    if (!count || count > 200000 || size < 0x35 * count || size > 32u << 20 || method > 1)
        return false;
    u64 base = method ? 48ull + stored : field(h + 28);
    if (base > fileSize || (!method && base < 48ull + size))
        return false;
    vector<u8> index;
    if (method) {
        if (!stored || stored > 32u << 20)
            return false;
        vector<u8> bytes(stored);
        if (!readExactAt(f, 48, bytes.data(), bytes.size()) ||
            !codec::inflateZlib(bytes.data(), bytes.size(), index, size, 32u << 20, true))
            return false;
    } else {
        index.resize(size);
        if (!readExactAt(f, 48, index.data(), size))
            return false;
    }
    size_t pos = 0;
    for (u32 i = 0; i < count; ++i) {
        if (size - pos < 0x35)
            return false;
        auto e = index.data() + pos;
        u32 n = field(e);
        u64 offset = base + field(e + 4), length = field(e + 8);
        if (n < 0x35 || n > size - pos || n > 0x1034 || !e[0x34] || offset + length > fileSize)
            return false;
        out.entries.push_back({fixedString(e + 0x34, n - 0x34), offset, length});
        if (info)
            info->push_back({field(e + 12), le(e + 48)});
        pos += n;
    }
    out.format = "DenSDK DAF2";
    // Some writers reserve 0x124 bytes per file, then pack variable-length
    // records at the start of this allocation and zero-fill its unused tail.
    if (pos != size && size != 0x124ull * count)
        return false;
    while (pos < size)
        if (index[pos++])
            return false;
    return true;
}
inline bool mountDenDaf1(FILE *f, u64 size, MountedPack &out) {
    return readDenDaf1(f, size, out, nullptr);
}
inline bool mountDen(FILE *f, u64 fileSize, MountedPack &out) {
    return readDen(f, fileSize, out, nullptr);
}
} // namespace ocha::pack
