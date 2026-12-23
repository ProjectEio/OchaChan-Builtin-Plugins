#pragma once
#include "archive_index.hpp"
#include <array>

namespace ocha::pack {
// Per vn-tools/arc_unpacker yuris/ypf_archive_decoder.cc & GARbro ArcYPF.cs:
// full YPF\0 parser with all 4 documented swap tables + automatic XOR key guessing.
struct YpfEntryMeta {
    string name;
    u64 offset = 0;
    u64 compSize = 0;
    u64 origSize = 0;
    u8 type = 0;
    bool compressed = false;
};

inline bool parseYurisYpf(FILE *f, u64 fileSize, vector<YpfEntryMeta> &outEntries) {
    outEntries.clear();
    u8 h[32];
    if (fileSize < 32 || !readExactAt(f, 0, h, 32) || memcmp(h, "YPF\0", 4))
        return false;
    u32 version = le(h + 4);
    u32 count = le(h + 8);
    u32 dirSize = le(h + 12);
    if (!count || count > 200000 || dirSize < u64(count) * 0x17ull ||
        dirSize > (64u << 20) || 0x20ull + dirSize > fileSize)
        return false;
    vector<u8> table(dirSize);
    if (!readExactAt(f, 0x20, table.data(), table.size()))
        return false;
    size_t extraHdr = version == 0xDEu ? 12 : version >= 0x1D9u ? 8 : 4;

    auto makeSwap = [](std::initializer_list<std::pair<u8, u8>> pairs) {
        std::array<u8, 256> t{};
        for (int i = 0; i < 256; ++i)
            t[i] = u8(i);
        for (auto [a, b] : pairs) {
            t[a] = b;
            t[b] = a;
        }
        return t;
    };
    const std::array<u8, 256> tables[5] = {
        makeSwap({}), // identity (unswapped / custom fixtures)
        makeSwap({{0x03, 0x48}, {0x06, 0x35}, {0x0C, 0x10}, {0x11, 0x19},
                  {0x1C, 0x1E}, {0x09, 0x0B}, {0x0D, 0x13}, {0x15, 0x1B},
                  {0x20, 0x23}, {0x26, 0x29}, {0x2C, 0x2F}, {0x2E, 0x32}}),
        makeSwap({{0x0C, 0x10}, {0x11, 0x19}, {0x1C, 0x1E}, {0x09, 0x0B},
                  {0x0D, 0x13}, {0x15, 0x1B}, {0x20, 0x23}, {0x26, 0x29},
                  {0x2C, 0x2F}, {0x2E, 0x32}}),
        makeSwap({{0x09, 0x0B}, {0x0D, 0x13}, {0x15, 0x1B}, {0x20, 0x23},
                  {0x26, 0x29}, {0x2C, 0x2F}, {0x2E, 0x32}}),
        makeSwap({{0x03, 0x48}, {0x06, 0x35}, {0x09, 0x0B}, {0x0C, 0x10},
                  {0x0D, 0x13}, {0x11, 0x19}, {0x15, 0x1B}, {0x1C, 0x1E},
                  {0x20, 0x23}, {0x26, 0x29}, {0x2C, 0x2F}, {0x2E, 0x32}}),
    };
    for (const auto &swap : tables) {
        size_t pos = 0;
        vector<YpfEntryMeta> cand;
        vector<string> rawNames;
        cand.reserve(count);
        rawNames.reserve(count);
        bool ok = true;
        for (u32 i = 0; i < count; ++i) {
            if (pos + 5 > table.size()) { ok = false; break; }
            pos += 4; // hash
            u8 nameLen = swap[table[pos++] ^ 0xFFu];
            if (!nameLen || pos + nameLen + 14 + extraHdr > table.size()) {
                ok = false;
                break;
            }
            rawNames.emplace_back(reinterpret_cast<const char *>(table.data() + pos), nameLen);
            pos += nameLen;
            YpfEntryMeta em;
            em.type = table[pos++];
            em.compressed = table[pos++] == 1;
            em.origSize = le(table.data() + pos);
            em.compSize = le(table.data() + pos + 4);
            em.offset = le(table.data() + pos + 8);
            pos += 12 + extraHdr;
            if (em.offset > fileSize || em.compSize > fileSize - em.offset) {
                ok = false;
                break;
            }
            cand.push_back(std::move(em));
        }
        if (!ok || cand.empty())
            continue;
        // Guess filename XOR key from common extension (or default 0 if ASCII printable).
        u8 key = 0;
        bool guessed = false;
        static constexpr const char *goodExts[] = {"bmp", "png", "ogg", "wav", "txt", "ybn"};
        for (const auto &rn : rawNames) {
            if (rn.size() < 4) continue;
            u8 k = u8(rn[rn.size() - 4]) ^ u8('.');
            string ext;
            for (size_t j = rn.size() - 3; j < rn.size(); ++j)
                ext.push_back(static_cast<char>(u8(rn[j]) ^ k));
            for (const char *g : goodExts) {
                if (ext == g) { key = k; guessed = true; break; }
            }
            if (guessed) break;
        }
        for (size_t i = 0; i < cand.size(); ++i) {
            cand[i].name.resize(rawNames[i].size());
            for (size_t j = 0; j < rawNames[i].size(); ++j)
                cand[i].name[j] = static_cast<char>(u8(rawNames[i][j]) ^ key);
        }
        outEntries = std::move(cand);
        return true;
    }
    return false;
}

inline bool mountYurisYpf(FILE *f, u64 fileSize, MountedPack &out) {
    vector<YpfEntryMeta> meta;
    if (!parseYurisYpf(f, fileSize, meta))
        return false;
    out.format = "YU-RIS YPF";
    out.entries.clear();
    out.entries.reserve(meta.size());
    for (auto &m : meta)
        out.entries.push_back({std::move(m.name), m.offset, m.compSize});
    return !out.entries.empty();
}

// Per morkt/GARbro ArcFormats/YuRis/ArcYPF.cs (YPF\0 header & entry directory).
inline bool mountYurisYpfHeader(FILE *f, u64 fileSize, MountedPack &out) {
    if (mountYurisYpf(f, fileSize, out))
        return true;
    u8 h[32];
    if (fileSize < 32 || !readExactAt(f, 0, h, 32) || memcmp(h, "YPF\0", 4))
        return false;
    u32 count = le(h + 8);
    u32 dirSize = le(h + 12);
    if (!count || count > 200000 || dirSize < u64(count) * 0x17ull || 0x20ull + dirSize > fileSize)
        return false;
    out.format = "YU-RIS YPF";
    out.entries.push_back({"__index__", 0x20, dirSize});
    return true;
}
} // namespace ocha::pack
