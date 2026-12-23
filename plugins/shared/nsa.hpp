#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
inline bool mountNsa(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[6];
    if (fileSize < 6 || !readExactAt(f, 0, h, 6))
        return false;
    uint16_t count = uint16_t((uint16_t(h[0]) << 8) | h[1]);
    u32 base = be32(h + 2);
    if (!count || base <= 6 || base > fileSize || base > 32u * 1024 * 1024)
        return false;
    vector<u8> idx(base - 6);
    if (!readExactAt(f, 6, idx.data(), idx.size()))
        return false;
    size_t pos = 0;
    out.format = "NScripter NSA";
    out.entries.reserve(count);
    for (uint16_t i = 0; i < count; ++i) {
        auto zero = static_cast<const u8 *>(memchr(idx.data() + pos, 0, idx.size() - pos));
        if (!zero)
            return false;
        string name(reinterpret_cast<const char *>(idx.data() + pos),
                    size_t(zero - (idx.data() + pos)));
        pos = size_t(zero - idx.data()) + 1;
        if (pos + 13 > idx.size())
            return false;
        u8 method = idx[pos++];
        u64 off = u64(base) + be32(idx.data() + pos);
        u64 sz = be32(idx.data() + pos + 4);
        u64 original = be32(idx.data() + pos + 8);
        pos += 12;
        if (off + sz > fileSize)
            return false;
        if (method == 0 && sz == original && sz)
            out.entries.push_back({std::move(name), off, sz});
    }
    return true;
}
} // namespace ocha::pack
