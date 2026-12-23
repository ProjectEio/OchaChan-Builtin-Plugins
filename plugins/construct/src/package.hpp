#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Construct 2/3 runtime bundle validator.
inline bool mountConstructRuntime(FILE *f, u64 fileSize, MountedPack &out) {
    if (fileSize < 12)
        return false;
    u64 cap = min<u64>(fileSize, 65536);
    string buf(static_cast<size_t>(cap), '\0');
    if (!readExactAt(f, 0, buf.data(), buf.size()))
        return false;
    if (buf.find("cr_createRuntime") != string::npos) {
        out.format = "Construct 2";
        out.entries.push_back({"c2runtime.js", 0, fileSize});
        return true;
    }
    if (buf.find("Construct") != string::npos) {
        out.format = "Construct 3";
        out.entries.push_back({"c3runtime.js", 0, fileSize});
        return true;
    }
    return false;
}
} // namespace ocha::pack
