#pragma once
#include "runtime/io.hpp"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace ocha::pack {
using namespace std;
using runtime::le;
using runtime::le16;
using runtime::u32;
using runtime::u64;
using runtime::u8;

struct PackedFile {
    string name;
    u64 offset = 0;
    u64 size = 0;
};

struct MountedPack {
    string format;
    string path;
    vector<PackedFile> entries;
};

inline u32 be32(const u8 *p) noexcept {
    return (u32(p[0]) << 24) | (u32(p[1]) << 16) | (u32(p[2]) << 8) | u32(p[3]);
}
inline u64 be64(const u8 *p) noexcept {
    return (u64(be32(p)) << 32) | u64(be32(p + 4));
}
inline u64 le64(const u8 *p) noexcept {
    return u64(le(p)) | (u64(le(p + 4)) << 32);
}

inline string fixedString(const u8 *p, size_t maxLen) {
    size_t n = 0;
    while (n < maxLen && p[n] != 0)
        ++n;
    return string(reinterpret_cast<const char *>(p), n);
}

inline bool readExactAt(FILE *f, u64 off, void *dst, size_t len) {
    if (!len)
        return true;
    return runtime::seekOffset(f, off, SEEK_SET) && fread(dst, 1, len, f) == len;
}

template <auto mount>
inline bool mountArchive(const char *absPath, MountedPack &out) {
    out = {};
    out.path = absPath;
    FILE *f = runtime::openBinary(absPath, "rb");
    if (!f)
        return false;
    u64 fileSize = runtime::seekOffset(f, 0, SEEK_END) ? runtime::tellOffset(f) : 0;
    bool ok = mount(f, fileSize, out);
    fclose(f);
    return ok && !out.entries.empty();
}
} // namespace ocha::pack
