#pragma once
#include "archive.hpp"

namespace ocha::majiro {
// Script timing must be repeatable during a bookmark replay without opening an
// audio device. Use the last PCM granule of this Vorbis stream, or a PCM chunk
// length. A loop has no natural endpoint, a stop or a fade can still end it.
inline int sampleDuration(const Bytes &data) {
    auto duration = [](u64 frames, u32 rate) {
        if (!frames || rate < 8000 || rate > 192000 || frames > u64(rate) * 86400)
            return -1;
        return int((frames * 1000 + rate - 1) / rate);
    };
    const u8 *b = data.data();
    size_t size = data.size();
    if (size >= 44 && !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WAVE", 4)) {
        u32 rate = 0, frame = 0;
        for (size_t at = 12; at + 8 <= size;) {
            const u8 *chunk = b + at;
            u32 length = le(chunk + 4);
            at += 8;
            if (length > size - at)
                return -1;
            if (!memcmp(chunk, "fmt ", 4)) {
                if (length < 16 || le16(b + at) != 1 || le16(b + at + 14) != 16)
                    return -1;
                auto channels = le16(b + at + 2);
                if (!channels || channels > 2)
                    return -1;
                rate = le(b + at + 4);
                frame = 2 * channels;
            } else if (!memcmp(chunk, "data", 4))
                return frame ? duration(length / frame, rate) : -1;
            at += length + (length & 1);
        }
        return -1;
    }
    u32 serial = 0, rate = 0;
    for (size_t at = 0; at + 27 <= size;) {
        const u8 *page = b + at;
        if (memcmp(page, "OggS", 4) || page[4] != 0 || page[26] > size - at - 27)
            return -1;
        at += 27 + page[26];
        size_t bytes = 0;
        for (unsigned i = 0; i < page[26]; ++i)
            bytes += page[27 + i];
        if (bytes > size - at)
            return -1;
        if (!rate) {
            if (!(page[5] & 2) || bytes < 30 || memcmp(b + at, "\1vorbis", 7))
                return -1;
            serial = le(page + 14);
            rate = le(b + at + 12);
        }
        if (le(page + 14) != serial)
            return -1;
        if (page[5] & 4)
            return duration(le(page + 6) | (u64(le(page + 10)) << 32), rate);
        at += bytes;
    }
    return -1;
}
} // namespace ocha::majiro
