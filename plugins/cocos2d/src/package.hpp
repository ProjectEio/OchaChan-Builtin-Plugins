#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Cocos2d project manifest validator (project.json containing "cocos2d").
inline bool mountCocos2dProject(FILE *f, u64 fileSize, MountedPack &out) {
    if (fileSize < 10 || fileSize > (4ull << 20))
        return false;
    string buf(static_cast<size_t>(fileSize), '\0');
    if (!readExactAt(f, 0, buf.data(), buf.size()))
        return false;
    if (buf.find("cocos2d") == string::npos && buf.find("engine_version") == string::npos)
        return false;
    out.format = "Cocos2d project";
    out.entries.push_back({"project.json", 0, fileSize});
    return true;
}
} // namespace ocha::pack
