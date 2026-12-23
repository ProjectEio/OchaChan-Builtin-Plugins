#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Official GameMaker IFF FORM chunk container (data.win / game.droid).
inline bool mountGameMakerWin(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[16];
    if (fileSize < 16 || !readExactAt(f, 0, h, 16) || memcmp(h, "FORM", 4))
        return false;
    u32 formSize = le(h + 4);
    if (8ull + formSize > fileSize)
        return false;
    u64 pos = 8;
    out.format = "GameMaker FORM";
    while (pos + 8 <= 8ull + formSize && out.entries.size() < 256) {
        u8 ch[8];
        if (!readExactAt(f, pos, ch, 8))
            return false;
        u32 sz = le(ch + 4);
        if (pos + 8 + sz > fileSize)
            return false;
        out.entries.push_back({string(reinterpret_cast<const char *>(ch), 4), pos + 8, sz});
        pos += 8 + sz;
    }
    return !out.entries.empty() && out.entries.front().name == "GEN8";
}
} // namespace ocha::pack
