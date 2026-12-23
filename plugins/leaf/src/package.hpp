#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/Leaf/ArcPAK.cs (KCAP v0/v1/v2 full entry table parser).
inline bool mountLeafKcap(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[0x38]{};
    if (fileSize < 0x28 || !readExactAt(f, 0, h, min<u64>(sizeof(h), fileSize)) ||
        memcmp(h, "KCAP", 4))
        return false;
    int version = -1;
    u32 count = le(h + 4);
    u64 indexOff = 8;
    u32 first = le(h + 0x20);
    if (count && count <= 200000 && u64(count) * 0x20ull + 8ull == first && first <= fileSize) {
        version = 0;
    } else if (fileSize >= 0x2c) {
        first = le(h + 0x24);
        if (count && count <= 200000 && u64(count) * 0x24ull + 8ull == first && first <= fileSize)
            version = 1;
    }
    if (version < 0 && fileSize >= 0x38) {
        count = le(h + 12);
        first = le(h + 0x34);
        if (count && count <= 200000 && u64(count) * 0x2cull + 0x10ull == first &&
            first <= fileSize) {
            version = 2;
            indexOff = 0x10;
        }
    }
    if (version < 0)
        return false;
    size_t stride = version == 0 ? 0x20 : version == 1 ? 0x24 : 0x2C;
    size_t nameOff = version == 0 ? 0x00 : 0x04;
    size_t nameLen = 0x18;
    size_t offPos = version == 0 ? 0x18 : version == 1 ? 0x1C : 0x24;
    size_t szPos = offPos + 4;
    u64 tblSize = u64(count) * stride;
    if (indexOff + tblSize > fileSize || tblSize > 64ull * 1024 * 1024)
        return false;
    vector<u8> table(static_cast<size_t>(tblSize));
    if (!readExactAt(f, indexOff, table.data(), table.size()))
        return false;
    vector<PackedFile> entries;
    entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        const u8 *e = table.data() + size_t(i) * stride;
        string name = fixedString(e + nameOff, nameLen);
        u64 off = le(e + offPos);
        u64 sz = le(e + szPos);
        if (name.empty() || off > fileSize || sz > fileSize - off)
            return false;
        entries.push_back({std::move(name), off, sz});
    }
    out.format = version == 0 ? "Leaf KCAP v0" : version == 1 ? "Leaf KCAP v1" : "Leaf KCAP v2";
    out.entries = std::move(entries);
    return !out.entries.empty();
}

// Per morkt/GARbro ArcFormats/Leaf/ArcPAK.cs (KCAP header & table validator).
inline bool mountLeafKcapHeader(FILE *f, u64 fileSize, MountedPack &out) {
    if (mountLeafKcap(f, fileSize, out))
        return true;
    u8 h[0x38];
    if (fileSize < 0x24 || !readExactAt(f, 0, h, min<u64>(sizeof(h), fileSize)) ||
        memcmp(h, "KCAP", 4))
        return false;
    u32 count = le(h + 4);
    u32 first = le(h + 0x20);
    if (count && count <= 200000 && (u64(count) * 0x20ull + 8ull == first) && first <= fileSize) {
        out.format = "Leaf KCAP v0";
        out.entries.push_back({"__index__", 8, u64(count) * 0x20ull});
        return true;
    }
    if (fileSize >= 0x2c) {
        first = le(h + 0x24);
        if (count && count <= 200000 && (u64(count) * 0x24ull + 8ull == first) && first <= fileSize) {
            out.format = "Leaf KCAP v1";
            out.entries.push_back({"__index__", 8, u64(count) * 0x24ull});
            return true;
        }
    }
    if (fileSize >= 0x38) {
        count = le(h + 12);
        first = le(h + 0x34);
        if (count && count <= 200000 && (u64(count) * 0x2cull + 0x10ull == first) &&
            first <= fileSize) {
            out.format = "Leaf KCAP v2";
            out.entries.push_back({"__index__", 0x10, u64(count) * 0x2cull});
            return true;
        }
    }
    return false;
}
} // namespace ocha::pack
