#pragma once
#include "archive_index.hpp"
#include <algorithm>

namespace ocha::pack {

// The second archive layout uses two independent permutations of the
// member descriptors and a dense array of 64-bit DATA addresses. Members
// are indexed by their declared numeric IDs. Their names are not paths.
inline uint16_t xuseCrc(uint16_t n, u8 value) {
    n ^= uint16_t(value << 8);
    for (int i = 0; i < 8; ++i)
        n = uint16_t((n << 1) ^ ((n & 0x8000) ? 0x1021 : 0));
    return n;
}
inline bool xuseValid(const u8 *p, size_t length) {
    uint16_t n = 0;
    while (length--)
        n = xuseCrc(n, *p++);
    return !n;
}
inline bool mountXuse2(FILE *f, u64 size, MountedPack &out) {
    u8 header[36];
    if (size < 108 || size > UINT32_MAX || !readExactAt(f, 0, header, sizeof header) ||
        ((memcmp(header, "XARC", 4) || le(header + 8) != 0x10013559) &&
         (memcmp(header, "MIKO", 4) || le(header + 8) != 0x1001df66)) ||
        le(header + 4) != 2 || le(header + 12) || !xuseValid(header, 22) ||
        memcmp(header + 22, "DFNM", 4) || le(header + 30) || !xuseValid(header + 22, 14))
        return false;
    auto count = le(header + 16), addresses = le(header + 26);
    if (!count || count > 65535 || addresses < 48 + count * 28 || addresses > 32u << 20 ||
        u64(addresses) + 4 + u64(count) * 12 > size)
        return false;
    vector<u8> index(addresses + 4 + count * 12);
    if (!readExactAt(f, 0, index.data(), index.size()))
        return false;
    auto base = index.data();
    if (memcmp(base + 36, "NDIX", 4) || memcmp(base + 40 + 8 * count, "EDIX", 4) ||
        memcmp(base + 44 + 16 * count, "CTIF", 4) || memcmp(base + addresses, "CADR", 4))
        return false;
    vector<bool> ids(count);
    u32 cursor = 48 + 16 * count;
    vector<u32> offsets;
    for (u32 i = 0; i < count; ++i) {
        if (cursor > addresses || addresses - cursor < 12)
            return false;
        auto p = base + cursor;
        u32 id = le16(p + 4), len = le16(p + 6);
        if (le16(p) != 0x1001 || le16(p + 2) || id >= count || ids[id] || !len || len > 1024 ||
            len > addresses - cursor - 12 || !xuseValid(p, 10) || !xuseValid(p + 10, len + 2))
            return false;
        ids[id] = true;
        offsets.push_back(cursor);
        cursor += 12 + len;
    }
    if (cursor != addresses)
        return false;
    for (auto pos : {40u, 44u + 8 * count}) {
        vector<u32> ordered;
        for (u32 i = 0; i < count; ++i) {
            auto item = base + pos + 8 * i;
            if (le16(item) != 0x1001 || !xuseValid(item, 8))
                return false;
            ordered.push_back(le(item + 2));
        }
        sort(ordered.begin(), ordered.end());
        if (ordered != offsets)
            return false;
    }
    out.format = !memcmp(header, "MIKO", 4) ? "MIKO 2" : "XARC 2";
    out.entries.reserve(count);
    u64 expected = index.size();
    vector<u8> block(64 * 1024);
    for (u32 i = 0; i < count; ++i) {
        auto row = base + addresses + 4 + 12 * i;
        if (le16(row) != 0x1001 || le64(row + 2) != expected || !xuseValid(row, 12) ||
            expected + 32 > size || !readExactAt(f, expected, header, 30) ||
            memcmp(header, "DATA", 4) || !xuseValid(header, 30))
            return false;
        u32 length = le(header + 24);
        u64 off = expected + 30;
        expected = off + length + 2;
        if (expected > size)
            return false;
        uint16_t sum = 0;
        for (u64 next = off; next < expected;) {
            size_t n = size_t(min<u64>(expected - next, block.size()));
            if (!readExactAt(f, next, block.data(), n))
                return false;
            for (size_t j = 0; j < n; ++j)
                sum = xuseCrc(sum, block[j]);
            next += n;
        }
        if (sum)
            return false;
        out.entries.push_back({to_string(i), off, length});
    }
    return expected == size;
}

// Per morkt/GARbro ArcFormats/Xuse/ArcXARC.cs (XARC archive layout).
inline bool mountXuseXarc(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[12];
    if (fileSize < 12 || !readExactAt(f, 0, h, 12))
        return false;
    if (!memcmp(h, "MIKO", 4) || (le(h + 4) == 2 && le(h + 8) == 0x10013559))
        return mountXuse2(f, fileSize, out);
    if (memcmp(h, "XARC", 4))
        return false;
    u32 count = le(h + 4);
    u32 firstOff = le(h + 8);
    if (!count || count > 200000 || u64(count) * 4ull + 10ull != firstOff || firstOff >= fileSize)
        return false;
    vector<u8> offs(static_cast<size_t>(count) * 4);
    if (!readExactAt(f, 8, offs.data(), offs.size()))
        return false;
    out.format = "Xuse XARC";
    out.entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        u64 base = le(offs.data() + size_t(i) * 4);
        u8 dh[0x20];
        if (base < firstOff || base + 0x20 > fileSize || !readExactAt(f, base, dh, 0x20) ||
            memcmp(dh, "DATA", 4))
            return false;
        unsigned nameLen = le16(dh + 0x18);
        u64 sz = le(dh + 0x1c);
        if (!nameLen || nameLen > 1024 || base + 0x22 + nameLen + sz > fileSize)
            return false;
        string name(nameLen, '\0');
        if (!readExactAt(f, base + 0x20, name.data(), nameLen))
            return false;
        out.entries.push_back({std::move(name), base + 0x22 + nameLen, sz});
    }
    return true;
}
} // namespace ocha::pack
