#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// CryEngine game.cfg manifest validator (sys_game_folder marker).
inline bool mountCryEngineCfg(FILE *f, u64 fileSize, MountedPack &out) {
    if (fileSize < 15 || fileSize > (2ull << 20))
        return false;
    string buf(static_cast<size_t>(min<u64>(fileSize, 65536)), '\0');
    if (!readExactAt(f, 0, buf.data(), buf.size()))
        return false;
    if (buf.find("sys_game_folder") == string::npos)
        return false;
    out.format = "CryEngine cfg";
    out.entries.push_back({"game.cfg", 0, fileSize});
    return true;
}
} // namespace ocha::pack
