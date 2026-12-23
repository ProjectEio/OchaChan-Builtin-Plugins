#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// GB Studio project validator (.gbsproj JSON with "_resourceType").
inline bool mountGbStudioProject(FILE *f, u64 fileSize, MountedPack &out) {
    if (fileSize < 16 || fileSize > (16ull << 20))
        return false;
    string buf(static_cast<size_t>(min<u64>(fileSize, 65536)), '\0');
    if (!readExactAt(f, 0, buf.data(), buf.size()))
        return false;
    if (buf.find("\"_resourceType\"") == string::npos)
        return false;
    out.format = "GB Studio";
    out.entries.push_back({"project.gbsproj", 0, fileSize});
    return true;
}
} // namespace ocha::pack
