#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Unreal Engine 4/5 .pak footer validator (v1-v11, magic 0x5A6F12E1).
inline bool mountUnrealPakFooter(FILE *f, u64 fileSize, MountedPack &out) {
    // Classic v1-v7 footer (44 bytes), v8+ adds encrypted/compression fields (up to 221 bytes).
    for (u64 tailSize : {u64(44), u64(45), u64(173), u64(204), u64(221)}) {
        if (fileSize < tailSize)
            continue;
        u8 foot[221]{};
        if (!readExactAt(f, fileSize - tailSize, foot, static_cast<size_t>(tailSize)))
            continue;
        // Magic sits at offset 0 (v1-v7), 1 (v8+), or 17 (if preceded by 16-byte GUID + 1-byte flag).
        for (size_t off : {size_t(0), size_t(1), size_t(17)}) {
            if (off + 24 > tailSize)
                continue;
            if (le(foot + off) == 0x5A6F12E1u) {
                u32 ver = le(foot + off + 4);
                u64 idxOff = le64(foot + off + 8);
                u64 idxSz = le64(foot + off + 16);
                if (ver >= 1 && ver <= 12 && idxOff <= fileSize && idxSz <= fileSize - idxOff) {
                    out.format = "UE PAK v" + to_string(ver);
                    out.entries.push_back({"__pak_index__", idxOff, idxSz});
                    return true;
                }
            }
        }
    }
    return false;
}

// Unreal Engine .uasset (PACKAGE_FILE_TAG 0x9E2A83C1), .pak footer & IoStore .utoc validator.
inline bool mountUnrealHeader(FILE *f, u64 fileSize, MountedPack &out) {
    if (mountUnrealPakFooter(f, fileSize, out))
        return true;
    u8 h[16];
    if (fileSize < 32 || !readExactAt(f, 0, h, 16))
        return false;
    if (le(h) == 0x9e2a83c1u) {
        out.format = "UE uasset";
        out.entries.push_back({"__uasset__", 0, fileSize});
        return true;
    }
    if (!memcmp(h, "-==--==--==--==-", 16)) {
        out.format = "UE IoStore utoc";
        out.entries.push_back({"__utoc__", 16, fileSize - 16});
        return true;
    }
    return false;
}
} // namespace ocha::pack
