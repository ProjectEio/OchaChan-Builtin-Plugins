#pragma once
#include "script.hpp"
#include <cmath>
#include <limits>
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_TGA
#define STBI_ONLY_BMP
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 8192
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define PLM_NO_STDIO
#define PL_MPEG_IMPLEMENTATION
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#pragma clang diagnostic ignored "-Wunused-parameter"
#endif
#include "../../../third_party/stb/stb_image.h"
#include "../../../third_party/pl_mpeg/pl_mpeg.h"
#ifdef __clang__
#pragma clang diagnostic pop
#endif

namespace taskforce {
struct Pixels {
    int w = 0, h = 0;
    vector<u32> rgba;
    bool dimensions(const Bytes &data) {
        if (data.empty() || data.size() > (32u << 20) ||
            !stbi_info_from_memory(data.data(), int(data.size()), &w, &h, nullptr))
            return false;
        return w > 0 && h > 0 && w <= 8192 && h <= 8192 && u64(w) * h <= 16777216;
    }
    bool decode(const Bytes &data) {
        if (!dimensions(data))
            return false;
        auto ptr = stbi_load_from_memory(data.data(), int(data.size()), &w, &h, nullptr, 4);
        if (!ptr)
            return false;
        rgba.resize(size_t(w) * h);
        memcpy(rgba.data(), ptr, rgba.size() * 4);
        stbi_image_free(ptr);
        return true;
    }
};
struct Movie {
    Bytes source;
    unique_ptr<plm_t, decltype(&plm_destroy)> decoder{nullptr, plm_destroy};
    Pixels image;
    double fps = 0;
    int frame = -1;
    bool finished = false;
    // Only decode in-memory MPEG-1 program streams. Reject other stream
    // formats at the command, before allocating a texture.
    static bool header(const Bytes &data, int &w, int &h) {
        if (data.size() < 32 || data.size() > (32u << 20) ||
            memcmp(data.data(), "\x00\x00\x01\xba", 4))
            return false;
        for (size_t i = 4; i + 12 < data.size() && i < 65536; ++i) {
            if (memcmp(data.data() + i, "\x00\x00\x01\xb3", 4))
                continue;
            auto seq = data.data() + i + 4;
            w = (seq[0] << 4) | (seq[1] >> 4);
            h = ((seq[1] & 15) << 8) | seq[2];
            int rate = seq[3] & 15;
            return w >= 16 && h >= 16 && !(w & 1) && !(h & 1) && w <= 2048 && h <= 2048 &&
                   rate >= 1 && rate <= 8;
        }
        return false;
    }
    bool start(Bytes data) {
        if (!header(data, image.w, image.h))
            return false;
        decoder.reset();
        source = std::move(data);
        decoder.reset(plm_create_with_memory(source.data(), source.size(), false));
        if (!decoder)
            return false;
        auto *p = decoder.get();
        plm_set_audio_enabled(p, false);
        fps = plm_get_framerate(p);
        if (plm_get_width(p) != image.w || plm_get_height(p) != image.h || !(fps > 0 && fps <= 60))
            return false;
        image.rgba.assign(size_t(image.w) * image.h, 0xff000000);
        frame = -1;
        finished = false;
        return sample(0, false);
    }
    bool sample(double ms, bool loop) {
        if (!decoder || !isfinite(ms) || ms < 0 || ms > 1.e9)
            return false;
        auto *p = decoder.get();
        int target = int(floor(ms * fps / 1000.));
        if (target < frame) {
            plm_rewind(p);
            frame = -1;
            finished = false;
        }
        if (finished || target == frame)
            return true;
        // Advance by bounded increments after a paused surface or a slow frame.
        int stop = min(target, frame + 120);
        plm_frame_t *current = nullptr;
        while (frame < stop) {
            auto *next = plm_decode_video(p);
            if (!next && loop) {
                plm_rewind(p);
                next = plm_decode_video(p);
            }
            if (!next) {
                if (frame < 0 || !plm_has_ended(p))
                    return false;
                finished = true;
                break;
            }
            if (next->width != unsigned(image.w) || next->height != unsigned(image.h))
                return false;
            current = next;
            ++frame;
        }
        if (current)
            plm_frame_to_rgba(current, reinterpret_cast<u8 *>(image.rgba.data()), image.w * 4);
        return frame >= 0;
    }
};
enum class Medium { Image, Movie, Audio };
struct Info {
    Medium kind;
    int w = 0, h = 0;
    int duration = 0;
    unsigned rate = 0, channels = 0, bits = 0, offset = 0, frames = 0;
    static bool wave(const Bytes &b, Info &out) {
        if (b.size() < 44 || memcmp(b.data(), "RIFF", 4) || memcmp(b.data() + 8, "WAVE", 4))
            return false;
        // Some Taskforce WAV encoders include the 8-byte RIFF header in
        // the outer size. The PCM chunk still needs its exact byte extent.
        auto span = le(b.data() + 4);
        if (span != b.size() - 8 && span != b.size())
            return false;
        for (size_t pos = 12; pos + 8 <= b.size();) {
            const u8 *p = b.data() + pos;
            u32 len = le(p + 4);
            if (len > b.size() - pos - 8)
                return false;
            if (!memcmp(p, "fmt ", 4) && len >= 16 && le16(p + 8) == 1) {
                out.channels = le16(p + 10);
                out.rate = le(p + 12);
                out.bits = le16(p + 22);
                if ((out.bits != 8 && out.bits != 16) || !out.channels || out.channels > 2 ||
                    le16(p + 20) != out.channels * out.bits / 8)
                    return false;
            }
            if (!memcmp(p, "data", 4)) {
                unsigned stride = out.channels * out.bits / 8;
                if (!stride || !len || len % stride || out.rate < 8000 || out.rate > 192000)
                    return false;
                out.offset = u32(pos + 8);
                out.frames = len / stride;
                out.duration = int(u64(out.frames) * 1000 / out.rate);
                return true;
            }
            pos += 8 + len + (len & 1);
        }
        return false;
    }
    static bool ogg(const Bytes &b, Info &out) {
        if (b.size() < 58)
            return false;
        size_t pos = 0;
        u64 samples = 0;
        bool last = false;
        while (pos + 27 <= b.size()) {
            auto p = b.data() + pos;
            if (last || memcmp(p, "OggS\0", 5))
                return false;
            size_t n = 27 + p[26];
            if (n > b.size() - pos)
                return false;
            if (!pos) {
                if (b.size() - pos - n < 30 || !(p[5] & 2) || memcmp(p + n, "\1vorbis", 7) ||
                    !p[n + 11] || p[n + 11] > 2)
                    return false;
                out.rate = le(p + n + 12);
                out.channels = p[n + 11];
                if (out.rate < 8000 || out.rate > 192000)
                    return false;
            }
            for (size_t i = 0; i < p[26]; ++i)
                n += p[27 + i];
            if (n > b.size() - pos)
                return false;
            last = p[5] & 4;
            if (last)
                samples = ocha::pack::le64(p + 6);
            pos += n;
        }
        if (!last || !samples || pos != b.size() || samples > u64(out.rate) * 7200)
            return false;
        out.frames = u32(samples);
        out.duration = int(samples * 1000 / out.rate);
        return true;
    }
};
// Resolution is by exact archive key. No basename search or extension substitution.
struct Assets : Program {
    mutable map<string, Info> meta;
    const Info *inspect(const string &key, Medium kind) const {
        if (auto m = meta.find(key); m != meta.end())
            return m->second.kind == kind ? &m->second : nullptr;
        auto it = files.find(key);
        if (it == files.end() || !it->second.size)
            return nullptr;
        auto data = it->second.read();
        Info info{kind};
        if (kind == Medium::Image) {
            if (!key.ends_with(".png") && !key.ends_with(".bmp") && !key.ends_with(".tga") &&
                !key.ends_with(".jpg") && !key.ends_with(".jpeg"))
                return nullptr;
            Pixels img;
            if (!img.decode(data))
                return nullptr;
            info.w = img.w;
            info.h = img.h;
        } else if (kind == Medium::Movie) {
            Movie movie;
            if (!movie.start(std::move(data)))
                return nullptr;
            info.w = movie.image.w;
            info.h = movie.image.h;
        } else if (key.ends_with(".wav")) {
            if (!Info::wave(data, info))
                return nullptr;
        } else if (!key.ends_with(".ogg") || !Info::ogg(data, info))
            return nullptr;
        return &meta.emplace(key, info).first->second;
    }
};
} // namespace taskforce
