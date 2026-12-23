#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Defold project manifest (game.project INI containing [project]).
inline bool mountDefoldProject(FILE *f, u64 fileSize, MountedPack &out) {
    if (fileSize < 9 || fileSize > (4ull << 20))
        return false;
    string buf(static_cast<size_t>(fileSize), '\0');
    if (!readExactAt(f, 0, buf.data(), buf.size()))
        return false;
    if (buf.find("[project]") == string::npos)
        return false;
    out.format = "Defold project";
    out.entries.push_back({"game.project", 0, fileSize});
    return true;
}
} // namespace ocha::pack
