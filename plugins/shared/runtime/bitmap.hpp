#pragma once
#include "resources.hpp"
#include <cmath>
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 8192
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#endif
#include "../../../third_party/stb/stb_image.h"
#ifdef __clang__
#pragma clang diagnostic pop
#endif

namespace ocha::runtime {
// Ordinary RGBA pixels. The caller supplies the centre, scale and clockwise angle in radians.
struct Bitmap {
    int w = 0, h = 0;
    std::vector<u32> pixels;
    bool decode(const playback::Bytes &data, size_t &remaining) {
        if (data.empty() || data.size() > 16u << 20 ||
            !stbi_info_from_memory(data.data(), int(data.size()), &w, &h, nullptr) || w <= 0 ||
            h <= 0 || w > 8192 || h > 8192 || size_t(w) * h > remaining)
            return false;
        auto p = stbi_load_from_memory(data.data(), int(data.size()), &w, &h, nullptr, 4);
        if (!p)
            return false;
        remaining -= size_t(w) * h;
        pixels.resize(size_t(w) * h);
        memcpy(pixels.data(), p, pixels.size() * 4);
        stbi_image_free(p);
        return true;
    }
    bool paint(u32 *dst, int width, int height, double x, double y, double sx, double sy,
               double radians, size_t &budget, u32 tint = 0xffffffff) const {
        using namespace std;
        if (!isfinite(x) || !isfinite(y) || !isfinite(sx) || !isfinite(sy) || !isfinite(radians) ||
            abs(sx) > 8192 || abs(sy) > 8192 || pixels.empty())
            return false;
        if (abs(sx) < 1e-6 || abs(sy) < 1e-6)
            return true;
        double c = cos(radians), s = sin(radians);
        double dx = (abs(c * sx * w) + abs(s * sy * h)) * .5,
               dy = (abs(s * sx * w) + abs(c * sy * h)) * .5;
        int x0 = int(clamp(floor(x - dx), 0., double(width))),
            x1 = int(clamp(ceil(x + dx), 0., double(width)));
        int y0 = int(clamp(floor(y - dy), 0., double(height))),
            y1 = int(clamp(ceil(y + dy), 0., double(height)));
        size_t cost = size_t(x1 - x0) * (y1 - y0);
        if (cost > budget)
            return false;
        budget -= cost;
        for (int j = y0; j < y1; j++) {
            double u = ((x0 + .5 - x) * c + (j + .5 - y) * s) / sx + w * .5,
                   v = ((j + .5 - y) * c - (x0 + .5 - x) * s) / sy + h * .5;
            for (int i = x0; i < x1; i++, u += c / sx, v -= s / sy) {
                if (u < 0 || v < 0 || u >= w || v >= h)
                    continue;
                u32 src = pixels[int(v) * w + int(u)], a = (src >> 24) * (tint >> 24) / 255;
                if (!a)
                    continue;
                u32 &d = dst[j * width + i];
                if (a == 255 && tint == 0xffffffff) {
                    d = src;
                    continue;
                }
                u32 rgb = 0xff000000;
                for (int b = 0; b < 24; b += 8) {
                    u32 f = ((src >> b) & 255) * ((tint >> b) & 255) / 255;
                    rgb |= ((f * a + ((d >> b) & 255) * (255 - a) + 127) / 255) << b;
                }
                d = rgb;
            }
        }
        return true;
    }
};
} // namespace ocha::runtime
