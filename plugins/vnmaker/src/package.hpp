#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Visual Novel Maker data/System.json validator.
inline bool mountVnMakerSystem(FILE *f, u64 fileSize, MountedPack &out) {
    if (fileSize < 2 || fileSize > (8ull << 20))
        return false;
    string buf(static_cast<size_t>(min<u64>(fileSize, 65536)), '\0');
    if (!readExactAt(f, 0, buf.data(), buf.size()))
        return false;
    if (buf.find('{') == string::npos || buf.find('}') == string::npos)
        return false;
    out.format = "Visual Novel Maker System.json";
    out.entries.push_back({"data/System.json", 0, fileSize});
    return true;
}
} // namespace ocha::pack
