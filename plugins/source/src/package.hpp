#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
// Official Valve Source Engine VPK v1/v2 directory tree parser.
inline bool readSourceTree(FILE *f, u64 fileSize, MountedPack &out, PackedFile *map) {
    u8 h[28];
    if (fileSize < 12 || !readExactAt(f, 0, h, 12))
        return false;
    if (le(h) != 0x55aa1234u)
        return false;
    u32 ver = le(h + 4);
    u32 treeSize = le(h + 8);
    u64 hdrSize = ver == 2 ? 28ull : ver == 1 ? 12ull : 0;
    if (!hdrSize || treeSize > 64u * 1024 * 1024 || hdrSize + treeSize > fileSize)
        return false;
    u64 payloadEnd = fileSize;
    if (map && ver == 2) {
        if (!readExactAt(f, 12, h + 12, 16))
            return false;
        payloadEnd = hdrSize + treeSize + le(h + 12);
        if (payloadEnd + le(h + 16) + le(h + 20) + le(h + 24) != fileSize)
            return false;
    }
    vector<u8> tree(static_cast<size_t>(treeSize));
    if (!readExactAt(f, hdrSize, tree.data(), tree.size()))
        return false;
    size_t pos = 0;
    auto readStr = [&](string &dst) -> bool {
        if (pos >= tree.size())
            return false;
        const void *nul = memchr(tree.data() + pos, 0, tree.size() - pos);
        if (!nul)
            return false;
        size_t len = static_cast<size_t>(static_cast<const u8 *>(nul) - (tree.data() + pos));
        dst.assign(reinterpret_cast<const char *>(tree.data() + pos), len);
        pos += len + 1;
        return true;
    };
    u64 dataBase = hdrSize + treeSize;
    vector<PackedFile> entries;
    string ext, dir, name;
    for (;;) {
        if (!readStr(ext))
            return false;
        if (ext.empty())
            break;
        for (;;) {
            if (!readStr(dir))
                return false;
            if (dir.empty())
                break;
            for (;;) {
                if (!readStr(name))
                    return false;
                if (name.empty())
                    break;
                if (pos + 18 > tree.size() || entries.size() >= 200000)
                    return false;
                u32 preload = le16(tree.data() + pos + 4);
                u32 archiveIdx = le16(tree.data() + pos + 6);
                u32 entryOff = le(tree.data() + pos + 8);
                u32 entryLen = le(tree.data() + pos + 12);
                u32 term = le16(tree.data() + pos + 16);
                pos += 18;
                if (term != 0xFFFFu || pos + preload > tree.size())
                    return false;
                pos += preload;
                string full = (dir == " " ? "" : dir + "/") + name + (ext == " " ? "" : "." + ext);
                // 0x7FFF means embedded inside this _dir.vpk after the tree.
                u64 off = archiveIdx == 0x7FFFu ? dataBase + entryOff : entryOff;
                if (archiveIdx == 0x7FFFu && (off > payloadEnd || entryLen > payloadEnd - off))
                    return false;
                entries.push_back({std::move(full), off, entryLen});
                if (map && ext.size() == 3 && runtime::lowerChar(ext[0]) == 'b' &&
                    runtime::lowerChar(ext[1]) == 's' && runtime::lowerChar(ext[2]) == 'p') {
                    if (!map->name.empty() || preload || archiveIdx != 0x7FFFu || !entryLen)
                        return false;
                    *map = entries.back();
                }
            }
        }
    }
    if (entries.empty() || pos != tree.size())
        return false;
    out.format = ver == 2 ? "Source VPK v2" : "Source VPK v1";
    out.entries = std::move(entries);
    return true;
}
inline bool mountSourceVpk(FILE *f, u64 fileSize, MountedPack &out) {
    return readSourceTree(f, fileSize, out, nullptr);
}

// Official Valve Source Engine VPK v1/v2 directory header.
inline bool mountSourceVpkHeader(FILE *f, u64 fileSize, MountedPack &out) {
    if (mountSourceVpk(f, fileSize, out))
        return true;
    u8 h[28];
    if (fileSize < 12 || !readExactAt(f, 0, h, 12))
        return false;
    if (le(h) != 0x55aa1234u)
        return false;
    u32 ver = le(h + 4);
    u32 treeSize = le(h + 8);
    u64 hdrSize = ver == 2 ? 28ull : ver == 1 ? 12ull : 0;
    if (!hdrSize || hdrSize + treeSize > fileSize)
        return false;
    out.format = ver == 2 ? "Source VPK v2" : "Source VPK v1";
    out.entries.push_back({"__tree__", hdrSize, treeSize});
    return true;
}
} // namespace ocha::pack
