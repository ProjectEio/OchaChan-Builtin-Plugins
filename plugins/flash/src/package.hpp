#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Official Adobe SWF header (FWS uncompressed, CWS zlib, ZWS LZMA).
inline bool mountFlashSwfHeader(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[8];
    if (fileSize < 8 || !readExactAt(f, 0, h, 8))
        return false;
    bool okSig = (!memcmp(h, "FWS", 3) || !memcmp(h, "CWS", 3) || !memcmp(h, "ZWS", 3));
    if (!okSig)
        return false;
    u32 declLen = le(h + 4);
    if (declLen < 8 || (h[0] == 'F' && declLen != fileSize))
        return false;
    out.format = h[0] == 'F' ? "SWF FWS" : h[0] == 'C' ? "SWF CWS" : "SWF ZWS";
    out.entries.push_back({"__swf__", 8, fileSize - 8});
    return true;
}
} // namespace ocha::pack
