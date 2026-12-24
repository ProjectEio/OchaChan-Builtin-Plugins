#pragma once
#include "expressions.hpp"
#include "runtime/reader.hpp"
#define STBI_ONLY_JPEG
#include "runtime/bitmap.hpp"

namespace giga {
struct Script : Code, Resources {
    mutable Vorbis decoder;
    mutable string failure;
    mutable map<string, pair<int, int>> pictures;
    mutable map<string, u32> durations;
    bool parse(const Bytes &input) {
        if (!load(input) || !link())
            return false;
        fingerprint = ocha::runtime::fnv1a(input.data(), u32(input.size()));
        decodeImage = decode;
        return true;
    }
    bool report(u32 pc, const string &reason) const {
        if (failure.empty())
            failure = where(pc) + " " + reason;
        return false;
    }
    static bool decode(const Resources &resources, const string &key, Image &out) {
        auto bytes = resources.read(key);
        if (key.ends_with(".bmp"))
            return loadBitmap(bytes, out);
        if (bytes.empty())
            return false;
        ocha::runtime::Bitmap pixels;
        size_t limit = 8u << 20;
        if (!pixels.decode(bytes, limit))
            return false;
        out.w = pixels.w;
        out.h = pixels.h;
        out.rgba = std::move(pixels.pixels);
        for (auto &value : out.rgba) {
            unsigned a = value >> 24;
            if (a == 255)
                continue;
            u32 rgb = value;
            value = a << 24;
            for (unsigned shift = 0; shift < 24; shift += 8)
                value |= ((((rgb >> shift) & 255) * a + 127) / 255) << shift;
        }
        return true;
    }
    bool resolveFile(string &key, initializer_list<const char *> extensions) const {
        key = resourceName(key);
        if (key.empty() || key.size() > 1024 || !ocha_valid_path(key.c_str()))
            return false;
        string found;
        for (auto e : extensions)
            if (key.ends_with(e))
                return find(key) != nullptr;
        for (auto e : extensions)
            if (find(key + e)) {
                if (!found.empty())
                    return false;
                found = key + e;
            }
        if (found.empty())
            return false;
        key = std::move(found);
        return true;
    }
    bool graphic(u32 pc, string &key) const {
        if (!resolveFile(key, {".bmp", ".png", ".jpg", ".jpeg"}))
            return report(pc, "未找到唯一的图像 " + key);
        if (pictures.contains(key))
            return true;
        Image item;
        if (!decode(*this, key, item))
            return report(pc, "图像格式无效 " + key);
        pictures.emplace(key, make_pair(int(item.w), int(item.h)));
        return true;
    }
    bool sound(u32 pc, string &key) const {
        if (!resolveFile(key, {".wav", ".ogg"}) || key.size() <= 4)
            return report(pc, "未找到唯一的音频 " + key);
        key.resize(key.size() - 4);
        if (durations.contains(key))
            return true;
        if (find(key + ".ogg") && find(key + ".wav"))
            return report(pc, "音轨重名 " + key);
        Track track(decoder);
        if (!track.open(*this, key, false) || !track.rate || !track.channels ||
            (!track.ogg && (!track.wavSize || track.wavSize % (2 * track.channels))))
            return report(pc, "音轨无效 " + key);
        u64 frames = 0;
        if (track.ogg) {
            while (track.refill()) {
                frames += track.frames;
                if (!track.frames || frames > u64(track.rate) * 3600)
                    return report(pc, "音轨长度无效 " + key);
            }
        } else
            frames = track.wavSize / (2 * track.channels);
        if (!frames)
            return report(pc, "音轨没有采样 " + key);
        durations.emplace(key, u32((1000 * frames + track.rate - 1) / track.rate));
        return true;
    }
};
} // namespace giga
