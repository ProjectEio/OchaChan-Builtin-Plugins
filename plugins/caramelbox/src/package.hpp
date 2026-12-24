#pragma once
#include "archive_index.hpp"
namespace caramel {
// ARC4 uses a little-endian byte position for the index. The older
// arc3 format stores a big-endian cluster index instead.
struct Header {
    bool arc4 = false;
    uint32_t version = 0, stride = 0, base = 0, indexBlock = 0, size = 0;
    uint32_t count = 0, recordBytes = 0, names = 0, nameBytes = 0, segments = 0, segmentBytes = 0;
    uint64_t offset = 0;
    bool read(FILE *f, uint64_t extent) {
        using namespace ocha::pack;
        u8 h[48]{};
        if (extent < 32 || !readExactAt(f, 0, h, 32))
            return false;
        arc4 = !memcmp(h, "ARC4", 4);
        if (arc4) {
            if (extent < 48 || !readExactAt(f, 32, h + 32, 16))
                return false;
            version = le(h + 4);
            size = le(h + 8);
            stride = le(h + 12);
            count = le(h + 16);
            offset = le(h + 20);
            recordBytes = le(h + 24);
            names = le(h + 28);
            nameBytes = le(h + 32);
            segments = le(h + 36);
            segmentBytes = le(h + 40);
            base = le(h + 44);
            if (version != 0x10000 || !count || count > 200000 || offset < 48 || names <= offset ||
                segments <= offset)
                return false;
        } else {
            if (memcmp(h, "arc3", 4))
                return false;
            version = be32(h + 4);
            stride = be32(h + 8);
            base = be32(h + 12);
            indexBlock = be32(h + 24);
            offset = u64(stride) * indexBlock;
            size = be32(h + 28);
            if (offset < 32)
                return false;
        }
        return stride && size && size <= (32u << 20) && offset <= extent && size <= extent - offset;
    }
};
} // namespace caramel
