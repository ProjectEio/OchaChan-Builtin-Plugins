#pragma once
#include "package.hpp"
#include "runtime/image.hpp"
#include <span>

namespace lambda_cls {
using namespace std;
using namespace ocha::playback;
using Slice = span<const u8>;
struct Frame {
    u32 width = 0, height = 0;
    int32_t x = 0, y = 0;
    u32 at = 0, size = 0;
};
// The exporter represents a fully cropped RGBA layer with zero area,
// a normal frame header and four aligned, empty plane records.
inline bool emptyLayer(Slice frame) {
    if (frame.size() < 112)
        return false;
    auto p = frame.data();
    if (le(p + 28) || le(p + 32) || p[48] != 1 || p[49] != 5 || le(p) < 112 ||
        u64(le(p)) + 64 != frame.size())
        return false;
    for (u32 i = 0; i < 4; ++i)
        if (le(p + 72 + 4 * i) != le(p) + 16 * i || le(p + 88 + 4 * i) != 2)
            return false;
    return all_of(frame.begin() + le(p), frame.end(), [](u8 x) { return x == 0; });
}
inline bool frames(Slice b, vector<Frame> &result) {
    if (b.size() < 40 || memcmp(b.data(), "CLS_TEXFILE", 11))
        return false;
    auto p = b.data();
    u32 total = le(p + 16), table = le(p + 20), offset = le(p + 24);
    if (!total || total > 256 || table < 32 || u64(table) + 8 > offset || offset >= b.size() ||
        le(p + 28) != b.size())
        return false;
    size_t pixels = 0;
    // The table references the final picture. Walk each stored frame header
    // so that preceding images in a multi-picture resource remain accessible.
    for (u32 n = 0; n < total; n++) {
        if (offset > b.size() || b.size() - offset < 112)
            return false;
        auto f = p + offset;
        Frame info{le(f + 28),          le(f + 32), int32_t(le(f + 36)),
                   int32_t(le(f + 40)), offset,     le(f + 12)};
        if (le16(f + 4) != 1 || info.width > 8192 || info.height > 8192 || info.size < 112 ||
            info.size > b.size() - offset || le(f) > info.size || le(f) < 112 || f[48] > 1 ||
            (f[49] != 2 && f[49] != 4 && f[49] != 5))
            return false;
        if ((!info.width || !info.height) && !emptyLayer(b.subspan(offset, info.size)))
            return false;
        auto area = info.width * info.height;
        if (area > 8u << 20 || (pixels += area) > 32u << 20)
            return false;
        result.push_back(info);
        offset += info.size;
    }
    return offset == b.size() && le(p + table) == result.back().at &&
           le(p + table + 4) == result.back().size;
}
inline unsigned word(const u8 *p) { return (unsigned(p[0]) << 8) | p[1]; }
inline bool channel(Slice s, bool compressed, u32 w, u32 h, Bytes &out) {
    unsigned type = 0;
    if (compressed) {
        if (s.size() < 2)
            return false;
        type = word(s.data());
        s = s.subspan(2);
    }
    out.assign(size_t(w) * h, 0);
    if (!type) {
        if (s.empty() || s.size() % h || s.size() / h > w)
            return false;
        size_t stride = s.size() / h;
        for (u32 y = 0; y < h; ++y)
            memcpy(out.data() + y * w, s.data() + y * stride, stride);
        return true;
    }
    if (type != 1 || s.size() < 2 * h)
        return false;
    size_t at = 2 * h;
    for (u32 y = 0; y < h; ++y) {
        unsigned size = word(s.data() + y * 2);
        if (size > s.size() - at)
            return false;
        size_t end = at + size;
        unsigned x = 0;
        while (at < end) {
            unsigned token = s[at++];
            unsigned count = token < 129 ? token + 1 : 257 - token;
            if (count > w - x)
                return false;
            if (token < 129) {
                if (count > end - at)
                    return false;
                memcpy(out.data() + y * w + x, s.data() + at, count);
                at += count;
            } else {
                if (at >= end)
                    return false;
                memset(out.data() + y * w + x, s[at++], count);
            }
            x += count;
        }
    }
    return at == s.size();
}
inline bool decode(Slice b, const Frame &frame, Image &image) {
    if (frame.at > b.size() || frame.size > b.size() - frame.at || frame.size < 112)
        return false;
    auto s = b.subspan(frame.at, frame.size);
    auto p = s.data();
    u32 w = frame.width, h = frame.height, n = p[49] - 1;
    if (!w && !h && emptyLayer(s)) {
        image = {};
        return true;
    }
    if (!w || !h || u64(w) * h > 8u << 20 || (n != 1 && n != 3 && n != 4))
        return false;
    image.w = w;
    image.h = h;
    image.rgba.assign(w * h, n == 3 ? 0xff000000u : 0);
    Bytes plane;
    auto valid = [&](u32 start, u32 size) {
        return start >= le(p) && start >= 112 && start <= s.size() && size &&
               size <= s.size() - start;
    };
    u32 previous = 0;
    for (u32 i = 0; i < n; ++i) {
        auto start = le(p + 72 + 4 * i), size = le(p + 88 + 4 * i);
        if (start < previous || !valid(start, size))
            return false;
        previous = start + size;
        auto data = s.subspan(start, size);
        if (!p[48] && n > 1) {
            if (i || size != n * w * h)
                return false;
            for (u32 j = 0; j < w * h; ++j) {
                auto pixel = data.data() + n * j;
                image.rgba[j] =
                    (opaqueBgr(pixel) & 0xffffffu) | (n == 4 ? u32(pixel[3]) << 24 : 0xff000000u);
            }
            return true;
        }
        if (!channel(data, p[48] != 0, w, h, plane))
            return false;
        if (n == 1) {
            auto off = le(p + 104), length = le(p + 108);
            if (!valid(off, length) || length % 4 || length > 1024)
                return false;
            for (u32 j = 0; j < w * h; ++j) {
                if (plane[j] >= length / 4)
                    return false;
                auto col = p + off + 4 * plane[j];
                image.rgba[j] = (opaqueBgr(col) & 0xffffffu) | (u32(col[3]) << 24);
            }
        } else {
            for (u32 j = 0; j < w * h; ++j)
                image.rgba[j] |= u32(plane[j]) << (8 * i);
        }
    }
    return true;
}
} // namespace lambda_cls
