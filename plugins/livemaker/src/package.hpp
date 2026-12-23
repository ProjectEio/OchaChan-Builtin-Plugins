#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/LiveMaker/ArcVF.cs (vff TpRandom decrypted full index parser).
inline bool mountLiveMakerVff(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[10];
    if (fileSize < 18 || !readExactAt(f, 0, h, 10) || memcmp(h, "vff\0", 4))
        return false;
    u32 count = le(h + 6);
    if (!count || count > 200000)
        return false;
    u32 cur = 0;
    auto nextRand = [&]() -> u32 {
        cur += cur << 2;
        cur += 0x75D6EE39u;
        return cur;
    };
    u64 pos = 10;
    vector<string> names;
    names.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        u8 nl[4];
        if (pos + 4 > fileSize || !readExactAt(f, pos, nl, 4))
            return false;
        pos += 4;
        u32 nameLen = le(nl);
        if (!nameLen || nameLen > 256 || pos + nameLen > fileSize)
            return false;
        string name(nameLen, '\0');
        if (!readExactAt(f, pos, name.data(), nameLen))
            return false;
        pos += nameLen;
        for (u32 k = 0; k < nameLen; ++k)
            name[k] = static_cast<char>(u8(name[k]) ^ u8(nextRand()));
        names.push_back(std::move(name));
    }
    cur = 0;
    u64 offTblBytes = u64(count + 1) * 8ull;
    if (pos + offTblBytes > fileSize || offTblBytes > 64ull * 1024 * 1024)
        return false;
    vector<u8> offsBuf(static_cast<size_t>(offTblBytes));
    if (!readExactAt(f, pos, offsBuf.data(), offsBuf.size()))
        return false;
    auto readOff = [&](size_t idx) -> int64_t {
        int64_t raw = static_cast<int64_t>(le64(offsBuf.data() + idx * 8));
        // C#: readInt64 ^ (int)GetRand32() sign-extends the 32-bit key to 64-bit.
        int64_t k = static_cast<int32_t>(nextRand());
        return raw ^ k;
    };
    int64_t prev = readOff(0);
    vector<PackedFile> entries;
    entries.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        int64_t next = readOff(size_t(i) + 1);
        if (prev < 0 || next < prev || u64(next) > fileSize)
            return false;
        entries.push_back({std::move(names[i]), u64(prev), u64(next - prev)});
        prev = next;
    }
    out.format = "LiveMaker vff";
    out.entries = std::move(entries);
    return !out.entries.empty();
}

// LiveMaker vff archive header validator.
inline bool mountLiveMakerVffHeader(FILE *f, u64 fileSize, MountedPack &out) {
    if (mountLiveMakerVff(f, fileSize, out))
        return true;
    u8 h[16];
    if (fileSize < 16 || !readExactAt(f, 0, h, 16) || memcmp(h, "vff", 3))
        return false;
    out.format = "LiveMaker vff";
    out.entries.push_back({"__vff__", 4, fileSize - 4});
    return true;
}
} // namespace ocha::pack
