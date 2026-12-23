#pragma once
#include "runtime/godot_pck.hpp"

namespace ocha::pack {
// Official Godot Engine PCK header format (v1 / v2 / v3).
inline bool mountGodotPckHeader(FILE *f, u64 fileSize, MountedPack &out) {
    if (mountGodotPck(f, fileSize, out))
        return true;
    u8 h[32];
    if (fileSize < 32 || !readExactAt(f, 0, h, 32) || memcmp(h, "GDPC", 4))
        return false;
    u32 fmtVer = le(h + 4);
    if (fmtVer > 3)
        return false;
    out.format = "Godot PCK v" + to_string(fmtVer);
    out.entries.push_back({"__pck__", 32, fileSize - 32});
    return true;
}
} // namespace ocha::pack
