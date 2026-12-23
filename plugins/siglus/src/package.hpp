#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Per xmoezzz/SiglusExtract PckCommon.h (SCENEHEADER full scene table parser).
inline bool mountSiglusPck(FILE *f, u64 fileSize, MountedPack &out) {
    u8 h[0x5C];
    if (fileSize < 0x5C || !readExactAt(f, 0, h, 0x5C))
        return false;
    u32 hdrSize = le(h);
    if (hdrSize < 0x5C || hdrSize > fileSize)
        return false;
    // SCENEHEADER pairs: SceneNameIndex (0x34), SceneName (0x3C), SceneInfo (0x44), SceneData (0x4C)
    u32 nameIdxOff = le(h + 0x34), nameIdxCnt = le(h + 0x38);
    u32 nameOff = le(h + 0x3C), nameCnt = le(h + 0x40);
    u32 infoOff = le(h + 0x44), infoCnt = le(h + 0x48);
    u32 dataOff = le(h + 0x4C);
    if (!infoCnt || infoCnt > 200000 || infoCnt != nameIdxCnt || infoCnt != nameCnt)
        return false;
    if (u64(nameIdxOff) + u64(nameIdxCnt) * 8ull > fileSize ||
        u64(infoOff) + u64(infoCnt) * 8ull > fileSize || nameOff >= fileSize ||
        dataOff >= fileSize)
        return false;
    vector<u8> nameIdx(size_t(nameIdxCnt) * 8), info(size_t(infoCnt) * 8);
    if (!readExactAt(f, nameIdxOff, nameIdx.data(), nameIdx.size()) ||
        !readExactAt(f, infoOff, info.data(), info.size()))
        return false;
    vector<PackedFile> entries;
    entries.reserve(infoCnt);
    for (u32 i = 0; i < infoCnt; ++i) {
        u32 nOff = le(nameIdx.data() + size_t(i) * 8);
        u32 nLen = le(nameIdx.data() + size_t(i) * 8 + 4); // UTF-16 code units
        u64 sOff = u64(dataOff) + le(info.data() + size_t(i) * 8);
        u64 sLen = le(info.data() + size_t(i) * 8 + 4);
        if (u64(nameOff) + u64(nOff) * 2ull + u64(nLen) * 2ull > fileSize ||
            sOff > fileSize || sLen > fileSize - sOff)
            return false;
        string name;
        if (nLen && nLen <= 512) {
            vector<u8> u16buf(size_t(nLen) * 2);
            if (!readExactAt(f, u64(nameOff) + u64(nOff) * 2ull, u16buf.data(), u16buf.size()))
                return false;
            for (u32 k = 0; k < nLen; ++k) {
                unsigned ch = le16(u16buf.data() + size_t(k) * 2);
                if (ch < 0x80)
                    name.push_back(static_cast<char>(ch));
                else
                    name.push_back('_');
            }
        }
        if (name.empty())
            name = "scene_" + to_string(i);
        entries.push_back({std::move(name) + ".ss", sOff, sLen});
    }
    out.format = "Siglus Scene.pck";
    out.entries = std::move(entries);
    return !out.entries.empty();
}

// VisualArt's SiglusEngine Scene.pck header validator (minimum 0x5C-byte header).
inline bool mountSiglusPckHeader(FILE *f, u64 fileSize, MountedPack &out) {
    if (mountSiglusPck(f, fileSize, out))
        return true;
    u8 h[16];
    if (fileSize < 0x5c || !readExactAt(f, 0, h, 16))
        return false;
    u32 hdrSize = le(h);
    if (hdrSize < 0x5c || hdrSize > fileSize)
        return false;
    out.format = "Siglus Scene.pck";
    out.entries.push_back({"__scene__", hdrSize, fileSize - hdrSize});
    return true;
}
} // namespace ocha::pack
