#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Pygame entry script validator (import pygame marker).
inline bool mountPygameScript(FILE *f, u64 fileSize, MountedPack &out) {
    if (fileSize < 13 || fileSize > (8ull << 20))
        return false;
    string buf(static_cast<size_t>(min<u64>(fileSize, 65536)), '\0');
    if (!readExactAt(f, 0, buf.data(), buf.size()))
        return false;
    if (buf.find("import pygame") == string::npos && buf.find("from pygame") == string::npos)
        return false;
    out.format = "Pygame";
    out.entries.push_back({"main.py", 0, fileSize});
    return true;
}
} // namespace ocha::pack
