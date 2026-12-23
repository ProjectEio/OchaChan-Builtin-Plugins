#pragma once
#include "archive_index.hpp"

namespace ocha::pack {
inline u32 srpgVersion(const void *data, size_t length) {
    if (length < 32 || memcmp(data, "SRPG\1\0\0\1", 8))
        return 0;
    u32 version = le(static_cast<const u8 *>(data) + 8);
    return version <= 65535 ? version : 0;
}
inline bool mountSrpgStudioProject(FILE *f, u64 fileSize, MountedPack &out) {
    u8 header[32];
    if (fileSize < sizeof(header) || fileSize > (32ull << 20) ||
        !readExactAt(f, 0, header, sizeof(header)) || !srpgVersion(header, sizeof(header)))
        return false;
    out.format = "SRPG Studio";
    out.entries.push_back({"project.srpgs", 0, fileSize});
    return true;
}
} // namespace ocha::pack
