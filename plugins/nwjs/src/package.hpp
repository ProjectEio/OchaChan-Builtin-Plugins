#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// NW.js package.json manifest validator ("node-webkit" / "nwjs" marker).
inline bool mountNwjsManifest(FILE *f, u64 fileSize, MountedPack &out) {
    if (fileSize < 10 || fileSize > (4ull << 20))
        return false;
    string buf(static_cast<size_t>(min<u64>(fileSize, 65536)), '\0');
    if (!readExactAt(f, 0, buf.data(), buf.size()))
        return false;
    if (buf.find("node-webkit") == string::npos && buf.find("\"nwjs\"") == string::npos &&
        buf.find("\"window\"") == string::npos)
        return false;
    out.format = "NW.js package.json";
    out.entries.push_back({"package.json", 0, fileSize});
    return true;
}
} // namespace ocha::pack
