#pragma once
#include "runtime/sound.hpp"

namespace winters {
using namespace ocha::playback;
inline bool pcm16(const Bytes &bytes) {
    if (bytes.size() < 44 || memcmp(bytes.data(), "RIFF", 4) ||
        le(bytes.data() + 4) != bytes.size() - 8 || memcmp(bytes.data() + 8, "WAVE", 4))
        return false;
    unsigned stride = 0;
    bool payload = false;
    for (size_t i = 12; i < bytes.size();) {
        if (bytes.size() - i < 8)
            return false;
        auto head = bytes.data() + i;
        auto n = le(head + 4);
        i += 8;
        if (n > bytes.size() - i || (n & 1) > bytes.size() - i - n)
            return false;
        if (!memcmp(head, "fmt ", 4)) {
            if (stride || n < 16 || le16(head + 8) != 1 || le16(head + 22) != 16)
                return false;
            stride = le16(head + 10) * 2;
            auto rate = le(head + 12);
            if ((stride != 2 && stride != 4) || rate < 8000 || rate > 192000 ||
                le(head + 16) != stride * rate || le16(head + 20) != stride)
                return false;
        } else if (!memcmp(head, "data", 4)) {
            if (!stride || !n || payload || n % stride)
                return false;
            payload = true;
        }
        i += n + (n & 1);
    }
    return payload;
}
inline bool oggClip(const Bytes &bytes) {
    bool end = false, continuation = false;
    u32 key = 0, page = 0;
    for (size_t i = 0; i < bytes.size();) {
        auto p = bytes.data() + i;
        auto remaining = bytes.size() - i;
        if (end || remaining < 27 || memcmp(p, "OggS\0", 5) || (p[5] & ~7) ||
            bool(p[5] & 1) != continuation || bool(p[5] & 2) != (i == 0))
            return false;
        unsigned count = p[26];
        if (remaining < 27 + count)
            return false;
        if (!i)
            key = le(p + 14);
        if (le(p + 14) != key || le(p + 18) != page++)
            return false;
        unsigned n = 0;
        for (unsigned j = 0; j < count; ++j)
            n += p[27 + j];
        if (n > remaining - 27 - count)
            return false;
        if (!i) {
            auto h = p + 27 + count;
            if (n < 30 || p[27] != 30 || memcmp(h, "\1vorbis", 7) || le(h + 7) || !h[11] ||
                h[11] > 2 || le(h + 12) < 8000 || le(h + 12) > 192000)
                return false;
        }
        if (count)
            continuation = p[26 + count] == 255;
        end = (p[5] & 4) != 0;
        i += 27 + count + n;
    }
    return end && !continuation;
}
} // namespace winters
