#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per morkt/GARbro ArcFormats/Cmvs/ArcCPZ.cs (CPZ header geometry + CPZ5 defaults).
struct CpzHeader {
    u8 version = 0;
    u32 dirCount = 0;
    u32 dirEntriesSize = 0;
    u32 fileEntriesSize = 0;
    u32 indexSize = 0;
    u32 indexOffset = 0;
    u32 indexKeySize = 0;
    u32 masterKey = 0;
    u32 cmvsMd5[4]{};
};

inline bool parseCmvsCpzHeader(FILE *f, u64 fileSize, CpzHeader &out) {
    u8 h[0x40]{};
    if (fileSize < 0x40 || !readExactAt(f, 0, h, 0x40) || memcmp(h, "CPZ", 3))
        return false;
    u8 ver = h[3];
    if (ver != '1' && ver != '2' && ver != '5' && ver != '6' && ver != '7')
        return false;
    out = {};
    out.version = u8(ver - '0');
    out.dirCount = le(h + 4);
    out.dirEntriesSize = le(h + 8);
    out.fileEntriesSize = le(h + 12);
    out.indexSize = out.dirEntriesSize + out.fileEntriesSize;
    out.indexOffset = 0x40;
    if (ver >= '5') {
        out.cmvsMd5[0] = le(h + 0x10);
        out.cmvsMd5[1] = le(h + 0x14);
        out.cmvsMd5[2] = le(h + 0x18);
        out.cmvsMd5[3] = le(h + 0x1C);
        out.masterKey = le(h + 0x20);
        out.indexKeySize = le(h + 0x28);
    }
    return out.dirCount <= 65536 && out.indexOffset + u64(out.indexSize) <= fileSize;
}

// Per morkt/GARbro ArcFormats/Cmvs/ArcCPZ*.cs (CPZ1/2/5/6/7 header validator).
inline bool mountCmvsCpzHeader(FILE *f, u64 fileSize, MountedPack &out) {
    CpzHeader ch;
    if (fileSize >= 0x40 && parseCmvsCpzHeader(f, fileSize, ch) && ch.indexSize) {
        out.format = string("CMVS CPZ") + char('0' + ch.version);
        out.entries.push_back({"__cpz_index__", ch.indexOffset, ch.indexSize});
        return true;
    }
    u8 h[16];
    if (fileSize < 32 || !readExactAt(f, 0, h, 16) || memcmp(h, "CPZ", 3))
        return false;
    u8 ver = h[3];
    if (ver != '1' && ver != '2' && ver != '5' && ver != '6' && ver != '7')
        return false;
    out.format = string("CMVS CPZ") + char(ver);
    out.entries.push_back({"__cpz__", 16, fileSize - 16});
    return true;
}
} // namespace ocha::pack
