#pragma once
#include "runtime/image.hpp"

#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_MAX_DIMENSIONS 8192
#define STBI_NO_STDIO
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-parameter"
#endif
#include "../../../third_party/stb/stb_image.h"
#ifdef __clang__
#pragma clang diagnostic pop
#endif

namespace winters {
using namespace ocha::playback;
struct Picture {
    Entry color;
    Entry mask;
    static bool bitmap(const Bytes &bytes) {
        if (bytes.size() < 54 || memcmp(bytes.data(), "BM", 2))
            return false;
        auto p = bytes.data();
        auto head = le(p + 14), offset = le(p + 10), w = le(p + 18);
        int32_t height = int32_t(le(p + 22));
        u32 h = height < 0 ? 0u - u32(height) : u32(height);
        auto bpp = le16(p + 28);
        if (head < 40 || 14ull + head > offset || le(p + 2) != bytes.size() || le16(p + 26) != 1 ||
            !w || !h || w > 8192 || h > 8192 || (le(p + 30) != 0 && le(p + 30) != 3) ||
            !(bpp == 1 || bpp == 4 || bpp == 8 || bpp == 16 || bpp == 24 || bpp == 32))
            return false;
        auto stride = ((u64(w) * bpp + 31) / 32) * 4;
        return offset + stride * h <= bytes.size();
    }
    bool load(Image &image) const {
        auto file = color.read();
        bool png = file.size() >= 24 && !memcmp(file.data(), "\x89PNG\r\n\x1a\n", 8);
        bool bmp = bitmap(file);
        bool jpeg = file.size() >= 10 && file[0] == 0xff && file[1] == 0xd8 && file[2] == 0xff;
        if (png && memcmp(file.data() + file.size() - 8, "IEND", 4))
            return false;
        if (jpeg && (file[file.size() - 2] != 0xff || file.back() != 0xd9))
            return false;
        int w = 0, h = 0, ch = 0;
        if (!(png || bmp || jpeg) ||
            !stbi_info_from_memory(file.data(), int(file.size()), &w, &h, &ch) || w <= 0 ||
            h <= 0 || u64(w) * h > (8u << 20))
            return false;
        auto pixels = stbi_load_from_memory(file.data(), int(file.size()), &w, &h, &ch, 4);
        if (!pixels)
            return false;
        image.w = unsigned(w);
        image.h = unsigned(h);
        image.rgba.resize(size_t(w) * h);
        memcpy(image.rgba.data(), pixels, image.rgba.size() * 4);
        stbi_image_free(pixels);
        if (!mask.size)
            return true;
        auto alpha = mask.read();
        int mw = 0, mh = 0;
        if (!bitmap(alpha) ||
            !stbi_info_from_memory(alpha.data(), int(alpha.size()), &mw, &mh, &ch) || mw != w ||
            mh != h)
            return false;
        auto a = stbi_load_from_memory(alpha.data(), int(alpha.size()), &mw, &mh, &ch, 1);
        if (!a)
            return false;
        for (size_t i = 0; i < image.rgba.size(); ++i)
            image.rgba[i] = (image.rgba[i] & 0xffffffu) | (u32(a[i]) << 24);
        stbi_image_free(a);
        return true;
    }
};
} // namespace winters
