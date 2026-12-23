#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/Noesis/ArcIGA.cs (IGA0 packed-uint directory parser).
inline bool mountNoesisIga0(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[16];
    if (fileSize < 18 || !readExactAt(f, 0, h, 16) || memcmp(h, "IGA0", 4))
        return false;
    u64 remain = fileSize - 0x10;
    if (remain > 32ull * 1024 * 1024)
        remain = 32ull * 1024 * 1024;
    vector<u8> buf(static_cast<size_t>(remain));
    if (!readExactAt(f, 0x10, buf.data(), buf.size()))
        return false;
    size_t pos = 0;
    auto readPackedUInt = [&](u32 &val) -> bool {
        val = 0;
        for (int i = 0; i < 5; ++i) {
            if (pos >= buf.size())
                return false;
            val = (val << 7) | buf[pos++];
            if (val & 1) {
                val >>= 1;
                return true;
            }
        }
        return false;
    };
    u32 indexLen = 0;
    if (!readPackedUInt(indexLen) || pos + indexLen > buf.size())
        return false;
    size_t endPos = pos + indexLen;
    struct RawEntry {
        u32 nameOff, off, sz;
    };
    vector<RawEntry> raws;
    while (pos < endPos) {
        RawEntry r{};
        if (!readPackedUInt(r.nameOff) || !readPackedUInt(r.off) || !readPackedUInt(r.sz))
            return false;
        raws.push_back(r);
        if (raws.size() > 200000)
            return false;
    }
    if (raws.empty() || pos != endPos)
        return false;
    u32 namesLen = 0;
    if (!readPackedUInt(namesLen) || pos + namesLen > buf.size())
        return false;
    u64 dataOff = 0x10ull + pos + namesLen;
    if (dataOff > fileSize)
        return false;
    out.format = "Noesis IGA0";
    out.entries.reserve(raws.size());
    for (size_t i = 0; i < raws.size(); ++i) {
        u32 nextNameOff = (i + 1 < raws.size()) ? raws[i + 1].nameOff : namesLen;
        if (nextNameOff < raws[i].nameOff)
            return false;
        u32 nameCount = nextNameOff - raws[i].nameOff;
        string name;
        name.reserve(nameCount);
        for (u32 k = 0; k < nameCount; ++k) {
            u32 ch = 0;
            if (!readPackedUInt(ch) || ch > 255)
                return false;
            name += char(ch);
        }
        u64 absOff = dataOff + raws[i].off;
        if (absOff + raws[i].sz > fileSize)
            return false;
        out.entries.push_back({std::move(name), absOff, raws[i].sz});
    }
    return !out.entries.empty();
}
} // namespace ocha::pack
