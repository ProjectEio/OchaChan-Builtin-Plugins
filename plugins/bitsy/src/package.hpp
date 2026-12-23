#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Bitsy game file validator (# BITSY VERSION marker).
inline bool mountBitsyGame(FILE *f, u64 fileSize, MountedPack &out) {
    if (fileSize < 16 || fileSize > (8ull << 20))
        return false;
    string buf(static_cast<size_t>(min<u64>(fileSize, 65536)), '\0');
    if (!readExactAt(f, 0, buf.data(), buf.size()))
        return false;
    if (buf.find("# BITSY VERSION") == string::npos)
        return false;
    out.format = "Bitsy";
    out.entries.push_back({"game.bitsy", 0, fileSize});
    return true;
}
} // namespace ocha::pack
