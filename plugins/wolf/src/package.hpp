#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/DxLib/ArcDX.cs (DXArchive v1-v7 key XOR header parser).
inline bool mountWolfDxaWithKey(FILE *f, u64 fileSize, const u8 *key, size_t keyLen,
                                MountedPack &out) {
    if (!key || !keyLen || fileSize < 0x1C)
        return false;
    auto xorBuf = [&](u8 *buf, size_t count, u64 offset) {
        size_t kp = static_cast<size_t>(offset % keyLen);
        for (size_t i = 0; i < count; ++i) {
            buf[i] ^= key[kp++];
            if (kp == keyLen)
                kp = 0;
        }
    };
    u8 sig[4];
    if (!readExactAt(f, 0, sig, 4))
        return false;
    xorBuf(sig, 4, 0);
    if (sig[0] != 'D' || sig[1] != 'X')
        return false;
    unsigned ver = le16(sig + 2);
    if (ver > 7)
        return false;
    u64 idxOff = 0, idxSz = 0, baseOff = 0;
    u32 fileTbl = 0, dirTbl = 0;
    if (ver <= 4) {
        u8 hdr[0x18];
        if (!readExactAt(f, 4, hdr, sizeof(hdr)))
            return false;
        xorBuf(hdr, sizeof(hdr), 4);
        idxSz = le(hdr);
        baseOff = le(hdr + 4);
        idxOff = le(hdr + 8);
        fileTbl = le(hdr + 0x0C);
        dirTbl = le(hdr + 0x10);
    } else if (ver >= 6) {
        if (fileSize < 0x30)
            return false;
        u8 hdr[0x2C];
        if (!readExactAt(f, 4, hdr, sizeof(hdr)))
            return false;
        xorBuf(hdr, sizeof(hdr), 4);
        idxSz = le(hdr);
        baseOff = le64(hdr + 4);
        idxOff = le64(hdr + 0x0C);
        fileTbl = static_cast<u32>(le64(hdr + 0x14));
        dirTbl = static_cast<u32>(le64(hdr + 0x1C));
    } else {
        return false;
    }
    if (!idxSz || idxOff > fileSize || idxSz > fileSize - idxOff || dirTbl >= idxSz ||
        fileTbl >= idxSz || baseOff > fileSize)
        return false;
    out.format = "WOLF DXArchive v" + to_string(ver);
    out.entries.push_back({"__index__", idxOff, idxSz});
    return true;
}

// WOLF RPG Editor DXArchive (.wolf) header validator ("DX" magic + version + headerSize).
inline bool mountWolfHeader(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[16];
    if (fileSize < 16 || !readExactAt(f, 0, h, 16) || memcmp(h, "DX", 2))
        return false;
    u32 tblSize = le(h + 4);
    if (!tblSize || tblSize > fileSize)
        return false;
    out.format = "WOLF DXArchive";
    out.entries.push_back({"__wolf__", 16, fileSize - 16});
    return true;
}
} // namespace ocha::pack
