#pragma once
#include "resources.hpp"
#include "gpu_renderer.hpp"
#ifdef __ANDROID__
#include <android/imagedecoder.h>
#include <android/bitmap.h>
#endif

namespace ocha::playback {
struct Image {
    u32 w = 0, h = 0;
    vector<u32> rgba;
};

// Screen stores premultiplied RGBA pixels. The alpha byte supplied by
// the container replaces any embedded alpha in the source color.
inline constexpr u32 premultiplied(u32 rgb, u8 alpha) {
    const u32 a = alpha;
    return (a << 24) | (((rgb >> 16 & 255) * a / 255) << 16) |
           (((rgb >> 8 & 255) * a / 255) << 8) | ((rgb & 255) * a / 255);
}

// Each command is either a literal run or a reference into the pixels already
// written. References may overlap. The indexed format uses a smaller dictionary.
inline bool unpack(const u8 *p, const u8 *end, u32 w, u32 h, bool mask, Bytes &out) {
    if (!w || !h || u64(w) * h > 8u * 1024 * 1024)
        return false;
    const int channels = mask ? 1 : 3;
    const unsigned bits = mask ? 3 : 2;
    if (end - p < channels)
        return false;
    out.resize(w * h * channels);
    memcpy(out.data(), p, channels);
    p += channels;
    size_t pos = channels;
    while (pos < out.size()) {
        if (p == end)
            return false;
        unsigned cmd = *p++;
        bool copy = cmd >= 128;
        unsigned maxCount = copy ? (1u << bits) - 1 : 127;
        size_t count = cmd & maxCount;
        if (count == maxCount) {
            if (end - p < 2)
                return false;
            count += le16(p);
            p += 2;
        }
        count = (count + (copy && mask ? 3 : 1)) * channels;
        if (count > out.size() - pos)
            return false;
        if (!copy) {
            if (size_t(end - p) < count)
                return false;
            memcpy(out.data() + pos, p, count);
            p += count;
        } else {
            int index = (cmd & 127) >> bits;
            int sameRow = mask ? 4 : 6;
            int back = index + 1;
            if (index >= sameRow) {
                int i = index - sameRow;
                int row = i / 7 + 1;
                int dx = (row == (mask ? 2 : 4) ? 2 : 3) - i % 7;
                back = row * int(w) - dx;
            }
            if (back <= 0 || size_t(back * channels) > pos)
                return false;
            size_t src = pos - back * channels;
            for (size_t i = 0; i < count; ++i)
                out[pos + i] = out[src + i];
        }
        pos += count;
    }
    return true;
}

inline u32 opaqueBgr(const u8 *p) {
    return 0xff000000u | (u32(p[0]) << 16) | (u32(p[1]) << 8) | p[2];
}

inline bool loadPalette(const Bytes &data, Image &image) {
    if (data.size() < 788 || memcmp(data.data(),
                                    "\x98\x5a\x92\x9a"
                                    "8_00",
                                    8))
        return false;
    auto p = data.data();
    u32 w = le(p + 8), h = le(p + 12), size = le(p + 16);
    Bytes indices;
    if (size > data.size() - 788 || !unpack(p + 788, p + 788 + size, w, h, true, indices))
        return false;
    image.w = w;
    image.h = h;
    image.rgba.reserve(indices.size());
    for (u8 index : indices)
        image.rgba.push_back(opaqueBgr(p + 20 + 3 * index));
    return true;
}

inline bool loadBitmap(const Bytes &data, Image &image) {
    auto p = data.data();
    if (data.size() < 54 || memcmp(p, "BM", 2) || le(p + 14) < 40 || le16(p + 26) != 1 ||
        le(p + 30) != 0)
        return false;
    u32 off = le(p + 10), w = le(p + 18), bits = le16(p + 28);
    int32_t height = int32_t(le(p + 22));
    u32 h = height < 0 ? 0u - u32(height) : u32(height);
    if (off < 14ull + le(p + 14) || !w || !h || u64(w) * h > 8u * 1024 * 1024 ||
        (bits != 24 && bits != 32))
        return false;
    u32 stride = (w * (bits / 8) + 3) & ~3u;
    if (off + u64(stride) * h > data.size())
        return false;
    image.w = w;
    image.h = h;
    image.rgba.resize(w * h);
    for (u32 y = 0; y < h; ++y) {
        auto row = p + off + stride * (height < 0 ? y : h - 1 - y);
        for (u32 x = 0; x < w; ++x)
            image.rgba[y * w + x] = opaqueBgr(row + x * (bits / 8));
    }
    return true;
}

inline bool platformImage(const Bytes &bytes, Image &image) {
#ifdef __ANDROID__
    AImageDecoder *decoder = nullptr;
    if (bytes.empty() || AImageDecoder_createFromBuffer(bytes.data(), bytes.size(), &decoder) != 0)
        return false;
    auto info = AImageDecoder_getHeaderInfo(decoder);
    int w = AImageDecoderHeaderInfo_getWidth(info), h = AImageDecoderHeaderInfo_getHeight(info);
    bool ok = w > 0 && h > 0 && u64(w) * h <= (8u << 20) &&
              !AImageDecoder_setAndroidBitmapFormat(decoder, ANDROID_BITMAP_FORMAT_RGBA_8888);
    if (ok) {
        image.rgba.resize(w * h);
        ok = !AImageDecoder_decodeImage(decoder, image.rgba.data(), w * 4, image.rgba.size() * 4);
        image.w = w;
        image.h = h;
    }
    AImageDecoder_delete(decoder);
    return ok;
#else
    (void)bytes;
    (void)image;
    return false;
#endif
}

inline bool loadImage(const Resources &arc, string name, Image &image) {
    image = {};
    if (arc.decodeImage)
        return arc.decodeImage(arc, name, image);
    name = lower(name);
    for (const char *ext : {".png", ".jpg", ".jpeg", ".webp"}) {
        if (name.ends_with(ext))
            return platformImage(arc.read(name), image);
        if (!arc.find(name + ".rct") && arc.find(name + ext))
            return platformImage(arc.read(name + ext), image);
    }
    if (name.ends_with(".bmp"))
        return loadBitmap(arc.read(name), image);
    if (name.ends_with(".rc8"))
        return loadPalette(arc.read(name), image);
    if (!name.ends_with(".rct") && !arc.find(name + ".rct")) {
        if (arc.find(name + ".rc8"))
            return loadPalette(arc.read(name + ".rc8"), image);
        return loadBitmap(arc.read(name + ".bmp"), image);
    }
    if (!name.ends_with(".rct"))
        name += ".rct";
    string maskName = name.substr(0, name.size() - 4) + "_.rc8";
    // Resolve TC01 base layers iteratively. Pure red in a delta means keep
    // the base pixel. Read only one decompressed layer at a time.
    vector<string> chain;
    Bytes raw;
    while (!name.empty()) {
        if (chain.size() >= 64 || find(chain.begin(), chain.end(), name) != chain.end())
            return false;
        chain.push_back(name);
        Bytes data = arc.read(name);
        if (data.size() < 20 || memcmp(data.data(),
                                       "\x98\x5a\x92\x9a"
                                       "TC0",
                                       7))
            return false;
        const u8 *p = data.data() + 20, *end = data.data() + data.size();
        u32 w = le(p - 12), h = le(p - 8), size = le(p - 4);
        if (!w || !h || u64(w) * h > 8u * 1024 * 1024 ||
            chain.size() * u64(w) * h > 64u * 1024 * 1024)
            return false;
        if (chain.size() > 1 && (image.w != w || image.h != h))
            return false;
        name.clear();
        if (data[7] == '1') {
            if (end - p < 2)
                return false;
            u32 len = le16(p);
            p += 2;
            if (len > u32(end - p) || len > 1024)
                return false;
            if (len) {
                if (p[len - 1])
                    return false;
                name = lower(utf8({reinterpret_cast<const char *>(p), len - 1}));
                p += len;
            }
        } else if (data[7] != '0')
            return false;
        if (size > u32(end - p) || !unpack(p, p + size, w, h, false, raw))
            return false;
        if (chain.size() == 1) {
            image.w = w;
            image.h = h;
            image.rgba.resize(w * h);
        }
        for (size_t i = 0; i < image.rgba.size(); ++i) {
            if (image.rgba[i])
                continue;
            auto c = &raw[i * 3];
            if (!name.empty() && c[2] == 255 && !c[1] && !c[0])
                continue;
            image.rgba[i] = opaqueBgr(c);
        }
    }
    if (const auto *mask = arc.find(maskName)) {
        Bytes data = mask->read();
        if (data.size() < 788 ||
            memcmp(data.data(),
                   "\x98\x5a\x92\x9a"
                   "8_00",
                   8) ||
            le(data.data() + 8) != image.w || le(data.data() + 12) != image.h ||
            le(data.data() + 16) > data.size() - 788 ||
            !unpack(data.data() + 788, data.data() + 788 + le(data.data() + 16), image.w, image.h,
                    true, raw))
            return false;
        for (size_t i = 0; i < image.rgba.size(); ++i) {
            image.rgba[i] = premultiplied(image.rgba[i], u8(255 - data[20 + 3 * raw[i]]));
        }
    }
    return true;
}

struct Screen : runtime::GpuRenderer {
    struct Texture {
        u32 id, w, h, used;
    };
    unordered_map<string, Texture> textures;
    size_t pixels = 0;
    void clear() {
        if (makeCurrent())
            for (auto &[name, t] : textures)
                deleteTexture(t.id);
        textures.clear();
        pixels = 0;
        destroy();
    }
    Texture texture(const Resources &arc, const string &name) {
        if (name.empty())
            return {};
        auto it = textures.find(name);
        if (it != textures.end()) {
            it->second.used = frameCount;
            return it->second;
        }
        Image img;
        if (!loadImage(arc, name, img))
            return {};
        while (!textures.empty() &&
               (pixels + img.rgba.size() > 24u * 1024 * 1024 || textures.size() >= 128)) {
            auto old = min_element(textures.begin(), textures.end(),
                                   [](auto &a, auto &b) { return a.second.used < b.second.used; });
            deleteTexture(old->second.id);
            pixels -= old->second.w * old->second.h;
            textures.erase(old);
        }
        auto id = uploadTexture(img.rgba.data(), img.w, img.h);
        if (!id)
            return {};
        pixels += img.rgba.size();
        return textures[name] = Texture{id, img.w, img.h, frameCount};
    }
};
} // namespace ocha::playback
