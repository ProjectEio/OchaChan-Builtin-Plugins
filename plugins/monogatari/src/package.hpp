#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Monogatari engine script/runtime validator.
inline bool mountMonogatariScript(FILE *f, u64 fileSize, MountedPack &out) {
    if (fileSize < 10 || fileSize > (8ull << 20))
        return false;
    string buf(static_cast<size_t>(min<u64>(fileSize, 65536)), '\0');
    if (!readExactAt(f, 0, buf.data(), buf.size()))
        return false;
    if (buf.find("Monogatari") == string::npos && buf.find("monogatari.script") == string::npos)
        return false;
    out.format = "Monogatari";
    out.entries.push_back({"monogatari.js", 0, fileSize});
    return true;
}
} // namespace ocha::pack
