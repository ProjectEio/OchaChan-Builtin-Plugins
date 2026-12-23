#pragma once
#include "archive.hpp"
#include "runtime/image.hpp"

namespace djsystem {
// FILECMB stores 8-bit palette bitmaps alongside BGR backgrounds, and
// uncompressed A8R8G8B8 DirectDraw surfaces for the window textures.
inline bool picture(const Bytes &data, Image &image) {
    auto p = data.data();
    if (data.size() < 54)
        return false;
    if (!memcmp(p, "DDS ", 4)) {
        if (data.size() < 128 || le(p + 4) != 124 || le(p + 76) != 32 ||
            (le(p + 80) & 0x45) != 0x41 || le(p + 84) != 0 || le(p + 88) != 32 ||
            le(p + 92) != 0xff0000 || le(p + 96) != 0xff00 || le(p + 100) != 255 ||
            le(p + 104) != 0xff000000)
            return false;
        u32 w = le(p + 16), h = le(p + 12), pitch = le(p + 20);
        if (!w || !h || w > 8192 || h > 8192 || u64(w) * h > (8u << 20) || pitch < w * 4 ||
            u64(pitch) * h > data.size() - 128)
            return false;
        image.w = w;
        image.h = h;
        image.rgba.resize(w * h);
        for (u32 y = 0; y < h; ++y)
            for (u32 x = 0; x < w; ++x) {
                auto src = p + 128 + pitch * y + 4 * x;
                image.rgba[y * w + x] = (opaqueBgr(src) & 0xffffff) | (u32(src[3]) << 24);
            }
        return true;
    }
    if (memcmp(p, "BM", 2) || le(p + 14) < 40 || le16(p + 26) != 1 || le(p + 30) != 0 ||
        le(p + 2) > data.size() || le(p + 10) < 14ull + le(p + 14))
        return false;
    if (le16(p + 28) != 8)
        return loadBitmap(data, image);
    u32 w = le(p + 18), height = le(p + 22), n = le(p + 46), off = le(p + 10);
    bool topDown = bool(height >> 31);
    u32 h = topDown ? 0u - height : height;
    if (!n)
        n = 256;
    u32 stride = (w + 3) & ~3u;
    if (!w || !h || w > 8192 || h > 8192 || w * h > 8u << 20 || n > 256 ||
        off < 14ull + le(p + 14) + 4 * n || off + u64(stride) * h > data.size())
        return false;
    image.w = w;
    image.h = h;
    image.rgba.resize(w * h);
    for (u32 y = 0; y < h; ++y) {
        const auto *row = p + off + stride * (topDown ? y : h - 1 - y);
        for (u32 x = 0; x < w; ++x) {
            if (row[x] >= n)
                return false;
            image.rgba[y * w + x] = opaqueBgr(p + 14 + le(p + 14) + 4 * row[x]);
        }
    }
    return true;
}

struct Clip {
    u32 start = 0, limit = 0, rate = 0, channels = 0, bits = 0, frames = 0;
    double duration() const { return frames * 1000. / rate; }
    bool pcm(const Bytes &bytes) {
        const auto *p = bytes.data();
        if (bytes.size() < 44 || memcmp(p, "RIFF", 4) || memcmp(p + 8, "WAVE", 4) ||
            le(p + 4) > bytes.size() - 8)
            return false;
        size_t end = 8 + le(p + 4);
        for (size_t at = 12; at + 8 <= end;) {
            u32 n = le(p + at + 4);
            auto id = p + at;
            at += 8;
            if (n > end - at)
                return false;
            if (!memcmp(id, "fmt ", 4)) {
                if (rate || n < 16 || le16(p + at) != 1)
                    return false;
                channels = le16(p + at + 2);
                rate = le(p + at + 4);
                bits = le16(p + at + 14);
                if (rate < 8000 || rate > 192000 || (channels != 1 && channels != 2) ||
                    (bits != 8 && bits != 16) || le16(p + at + 12) != channels * (bits / 8) ||
                    le(p + at + 8) != rate * channels * (bits / 8))
                    return false;
            }
            if (!memcmp(id, "data", 4)) {
                if (!rate || !n || start || n % (channels * (bits / 8)))
                    return false;
                start = u32(at);
                limit = start + n;
                frames = n / (channels * (bits / 8));
            }
            at += n + (n & 1);
        }
        return frames != 0;
    }
    bool mpeg(const Bytes &bytes) {
        auto p = bytes.data();
        if (bytes.size() < 8)
            return false;
        limit = u32(bytes.size());
        if (limit >= 128 && !memcmp(p + limit - 128, "TAG", 3))
            limit -= 128;
        if (limit >= 10 && !memcmp(p, "ID3", 3)) {
            if ((p[6] | p[7] | p[8] | p[9]) & 128)
                return false;
            start = 10 + (u32(p[6]) << 21) + (u32(p[7]) << 14) + (u32(p[8]) << 7) + p[9];
            if (p[3] == 4 && (p[5] & 16))
                start += 10;
            if (start > limit)
                return false;
        }
        // Some encoders reserve a zero-filled first frame for a seek table.
        while (start < limit && !p[start])
            ++start;
        constexpr int kbps[2][16] = {
            {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0},
            {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0}};
        constexpr u32 rates[] = {44100, 48000, 32000};
        for (u32 at = start; at < limit;) {
            if (limit - at < 4)
                return false;
            auto s = p + at;
            u32 version = (s[1] >> 3) & 3u, index = (s[2] >> 2) & 3u;
            if (s[0] != 255 || (s[1] & 0xe6) != 0xe2 || version == 1 || index == 3)
                return false;
            bool v1 = version == 3;
            u32 hz = rates[index] >> (v1 ? 0 : version == 2 ? 1 : 2), ch = s[3] >= 192 ? 1 : 2;
            u32 k = kbps[v1][s[2] >> 4];
            if (!k || (rate && (rate != hz || channels != ch)))
                return false;
            rate = hz;
            channels = ch;
            u32 size = (v1 ? 144000u : 72000u) * k / hz + ((s[2] >> 1) & 1u);
            if (size < 8 || size > limit - at || frames > u64(rate) * 3600)
                return false;
            at += size;
            frames += v1 ? 1152 : 576;
        }
        return frames > 0;
    }
};
struct Assets : Library {
    map<string, Clip> audio;
    map<string, pair<u32, u32>> images;
    u64 decoded = 0;
    bool check(const string &key, bool visual) {
        if (!files.contains(key))
            return fail("DJSYSTEM 缺少资源 " + key);
        if (visual ? images.contains(key) : audio.contains(key))
            return true;
        auto data = files.at(key).read();
        if (data.empty() || (decoded += data.size()) > 4ull << 30)
            return fail("DJSYSTEM 资源范围错误 " + key);
        hash(key);
        hash(to_string(data.size()));
        if (visual) {
            Image pic;
            if (!picture(data, pic))
                return fail("DJSYSTEM 图像损坏或格式不支持 " + key);
            images[key] = {pic.w, pic.h};
        } else {
            Clip clip;
            if (!(key.ends_with(".wav")
                      ? clip.pcm(data)
                      : (key.ends_with(".mp3") || key.ends_with(".vic")) && clip.mpeg(data)))
                return fail("DJSYSTEM 音频损坏或格式不支持 " + key);
            audio[key] = clip;
        }
        return true;
    }
};
} // namespace djsystem
