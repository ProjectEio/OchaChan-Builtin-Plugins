#pragma once
#include "runtime/image.hpp"

namespace activesoft {
using namespace ocha::playback;

// ActiveSoft EDT and ED8, documented by GARbro/ArcFormats/ActiveSoft/ImageEDT.cs
// and monyarm/game-research. Bits arrive LSB first but make MSB-first fields.
struct Bits {
    const u8 *p;
    size_t remaining;
    unsigned bit = 0;
    bool valid = true;
    unsigned get(unsigned n = 1) {
        unsigned result = 0;
        while (n--) {
            if (!remaining) {
                valid = false;
                return 0;
            }
            result = (result << 1) | ((*p >> bit) & 1);
            if (++bit == 8) {
                bit = 0;
                ++p;
                --remaining;
            }
        }
        return result;
    }
    unsigned length() {
        unsigned n = 0;
        while (get()) {
            if (++n > 23) {
                valid = false;
                return 0;
            }
        }
        return (1u << n) | get(n);
    }
};

inline u32 rgb(const u8 *bgr) {
    return 0xff000000u | (u32(bgr[0]) << 16) | (u32(bgr[1]) << 8) | bgr[2];
}
inline bool copyRun(Image &out, size_t &at, int delta, unsigned count) {
    if (delta >= 0 || size_t(-delta) > at || count > out.rgba.size() - at)
        return false;
    while (count--) {
        out.rgba[at] = out.rgba[at - size_t(-delta)];
        ++at;
    }
    return true;
}

inline bool trueColor(const Bytes &b, Image &out) {
    if (b.size() < 34 || le(b.data() + 22) != 0)
        return false; // No EDT_DIFF base required
    u32 flags = le(b.data() + 26), bytes = le(b.data() + 30);
    if (34ull + flags + bytes != b.size() || !bytes || bytes % 3)
        return false;
    Bits bits{b.data() + 34, flags};
    auto colors = b.data() + 34 + flags;
    const auto end = colors + bytes;
    out.rgba.resize(out.w * out.h);
    out.rgba[0] = rgb(colors);
    colors += 3;
    size_t at = 1;
    auto shift = [&](unsigned n) {
        if (n >= 28)
            return int(n) - 32;
        return (int(n / 7) - 4) * int(out.w) + int(n % 7) - 3;
    };
    while (at < out.rgba.size()) {
        if (!bits.get()) {
            if (!bits.valid || colors == end)
                return false;
            out.rgba[at++] = rgb(colors);
            colors += 3;
        } else if (!bits.get()) {
            int off = shift(bits.get(5));
            auto n = bits.length();
            if (!bits.valid || !copyRun(out, at, off, n))
                return false;
        } else {
            constexpr unsigned slot[] = {24, 23, 25, 17};
            int off = bits.get() ? shift(slot[bits.get(2)]) : -1;
            if (off >= 0 || size_t(-off) > at)
                return false;
            u32 prior = out.rgba[at - size_t(-off)], next = 0xff000000;
            for (int channel = 16; channel >= 0; channel -= 8) {
                int c = clamp(int((prior >> channel) & 255), 2, 253);
                if (bits.get()) {
                    int step = 1 + int(bits.get());
                    c += bits.get() ? step : -step;
                }
                next |= u32(c) << channel;
            }
            if (!bits.valid)
                return false;
            out.rgba[at++] = next;
        }
    }
    return colors == end;
}
inline bool indexed(const Bytes &b, Image &out) {
    if (b.size() < 26)
        return false;
    u32 count = le(b.data() + 18), size = le(b.data() + 22);
    if (!count || count > 256 || !size || size > b.size() - 26)
        return false;
    auto palette = b.size() - 26 - size;
    if (palette != count * 3 && palette != count * 4)
        return false;
    auto step = palette / count;
    Bits bits{b.data() + 26 + palette, size};
    constexpr int x[] = {-1, 0, -2, -1, 1, 0, -2, 2, -2, -1, 1, 2, 0, -1};
    constexpr int y[] = {0, 1, 0, 1, 1, 2, 1, 1, 2, 2, 2, 2, 3, 3};
    out.rgba.resize(out.w * out.h);
    size_t at = 0;
    while (at < out.rgba.size()) {
        auto id = bits.get(8);
        if (!bits.valid || id >= count)
            return false;
        out.rgba[at++] = rgb(b.data() + 26 + id * step);
        if (at == out.rgba.size() || bits.get())
            continue;
        unsigned last = 14;
        while (at < out.rgba.size()) {
            unsigned k = 0;
            if (bits.get()) {
                if (bits.get())
                    k = bits.get() + 1;
                k = k * 2 + bits.get() + 1;
            }
            k = 2 * k + bits.get();
            if (k == last)
                break;
            last = k;
            auto n = bits.length() + (k >= 2);
            if (!bits.valid || !copyRun(out, at, x[k] - int(out.w) * y[k], n))
                return false;
        }
    }
    return bits.valid;
}
inline bool decode(const Resources &assets, const string &key, Image &out) {
    auto b = assets.read(key);
    if (b.size() < 26 || le16(b.data() + 10) != 256 ||
        memcmp(b.data() + 5, "\x8d\x5d\x8c\xcb\0", 5))
        return false;
    out.w = le16(b.data() + 14);
    out.h = le16(b.data() + 16);
    if (!out.w || !out.h || u64(out.w) * out.h > (8u << 20))
        return false;
    if (key.ends_with(".edt") && !memcmp(b.data(), ".TRUE", 5))
        return trueColor(b, out);
    if ((key.ends_with(".ed8") || key.ends_with(".sal")) && !memcmp(b.data(), ".8Bit", 5))
        return indexed(b, out);
    return false;
}
} // namespace activesoft
