#pragma once
#include "runtime/image.hpp"
namespace shiinario {
using namespace ocha::playback;

// S25 non-differential frames. Offsets of both frames and rows are absolute.
// Layout reference: OpenShiina.Core/Formats/S25Format.cs
struct Frame {
    int x = 0, y = 0;
    u32 w = 0, h = 0;
    static bool row(const Bytes &b, size_t p, u32 width, u32 *dst) {
        if (p + 2 > b.size())
            return false;
        size_t end = p + 2 + le16(&b[p]);
        if (end > b.size())
            return false;
        p += 2 + (p & 1);
        for (u32 left = width; left;) {
            p += p & 1;
            if (p + 2 > end)
                return false;
            u32 tag = le16(&b[p]), op = tag >> 13, n = tag & 2047;
            p += 2 + ((tag >> 11) & 3);
            if (p > end)
                return false;
            if (!n) {
                if (p + 4 > end)
                    return false;
                n = le(&b[p]);
                p += 4;
            }
            if (!n || n > left || op > 5)
                return false;
            left -= n;
            if (op < 2) {
                dst += n;
                continue;
            }
            const u32 pixel = op >= 4 ? 4 : 3;
            const bool run = op & 1;
            if (p + (run ? 1 : n) * pixel > end)
                return false;
            for (u32 i = 0; i < n; ++i) {
                auto q = b.data() + p + (run ? 0 : i * pixel);
                u32 a = pixel == 4 ? *q++ : 255;
                *dst++ = (a << 24) | (u32(q[0]) << 16) | (u32(q[1]) << 8) | q[2];
            }
            p += (run ? 1 : n) * pixel;
        }
        return p == end || ((p & 1) && p + 1 == end);
    }
    bool decode(const Bytes &b, u32 slot, Image &out) {
        if (b.size() < 12 || memcmp(b.data(), "S25\0", 4))
            return false;
        u32 count = le(&b[4]);
        if (slot >= count || count > 0xfffff || 8 + count * 4 > b.size())
            return false;
        size_t at = le(&b[8 + slot * 4]);
        if (at < 8 + count * 4 || at + 20 > b.size())
            return false;
        w = le(&b[at]);
        h = le(&b[at + 4]);
        x = int(le(&b[at + 8]));
        y = int(le(&b[at + 12]));
        if (!w || !h || w > 8192 || h > 8192 || w * h > 8388608 || x < -16384 || x > 16384 ||
            y < -16384 || y > 16384 || (le(&b[at + 16]) >> 31) || at + 20 + h * 4 > b.size())
            return false;
        out = {w, h, vector<u32>(w * h)};
        for (u32 i = 0; i < h; ++i) {
            u32 pos = le(&b[at + 20 + 4 * i]);
            if (pos < 8 + count * 4 || !row(b, pos, w, out.rgba.data() + i * w))
                return false;
        }
        return true;
    }
};
} // namespace shiinario
