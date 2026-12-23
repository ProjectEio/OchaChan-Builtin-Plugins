#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Light.vn settings.xml manifest validator.
inline bool mountLightVnSettings(FILE *f, u64 fileSize, MountedPack &out) {
    if (fileSize < 10 || fileSize > (4ull << 20))
        return false;
    string buf(static_cast<size_t>(min<u64>(fileSize, 65536)), '\0');
    if (!readExactAt(f, 0, buf.data(), buf.size()))
        return false;
    if (buf.find("<settings") == string::npos)
        return false;
    out.format = "Light.vn settings.xml";
    out.entries.push_back({"settings.xml", 0, fileSize});
    return true;
}
} // namespace ocha::pack
