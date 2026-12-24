#pragma once
#include "picture.hpp"
#include "audio.hpp"

#define PLM_NO_STDIO
#define PL_MPEG_IMPLEMENTATION
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#pragma clang diagnostic ignored "-Wunused-parameter"
#endif
#include "../../../third_party/pl_mpeg/pl_mpeg.h"
#ifdef __clang__
#pragma clang diagnostic pop
#endif

namespace winters {
struct Movie {
    Bytes bytes;
    using Source = unique_ptr<plm_t, decltype(&plm_destroy)>;
    Source decoder{nullptr, plm_destroy};
    double rate = 0;
    bool sound = false;
    Image frame;
    unsigned shown = 0;
    bool open(const Entry &source) {
        decoder.reset();
        bytes = source.read(128u << 20);
        if (bytes.size() < 32 || memcmp(bytes.data(), "\0\0\1\xba", 4))
            return false;
        decoder.reset(plm_create_with_memory(bytes.data(), bytes.size(), false));
        auto video = decoder.get();
        if (!video || plm_get_num_video_streams(video) != 1 || plm_get_num_audio_streams(video) > 1)
            return false;
        sound = plm_get_num_audio_streams(video) == 1;
        plm_set_audio_enabled(video, false);
        if (!plm_has_headers(video))
            return false;
        rate = plm_get_framerate(video);
        auto w = plm_get_width(video), h = plm_get_height(video);
        if (!(rate > 0 && rate <= 60) || w <= 0 || h <= 0 || w > 2048 || h > 2048)
            return false;
        frame.w = unsigned(w);
        frame.h = unsigned(h);
        frame.rgba.assign(size_t(w) * size_t(h), 0xff000000u);
        shown = 0;
        return true;
    }
    bool seek(unsigned index) {
        if (!decoder || index >= 60000)
            return false;
        if (index + 1 < shown) {
            plm_rewind(decoder.get());
            shown = 0;
        }
        while (shown <= index) {
            auto next = plm_decode_video(decoder.get());
            if (!next || next->width != frame.w || next->height != frame.h)
                return false;
            if (shown == index)
                plm_frame_to_rgba(next, reinterpret_cast<u8 *>(frame.rgba.data()), frame.w * 4);
            ++shown;
        }
        return true;
    }
    bool audio(Track &out) {
        Source src(plm_create_with_memory(bytes.data(), bytes.size(), false), plm_destroy);
        if (!src)
            return false;
        plm_set_video_enabled(src.get(), false);
        int hz = plm_get_samplerate(src.get());
        if (hz < 8000 || hz > 48000)
            return false;
        out.rate = unsigned(hz);
        out.channels = 2;
        out.data.clear();
        while (auto part = plm_decode_audio(src.get())) {
            if (part->count != PLM_AUDIO_SAMPLES_PER_FRAME ||
                out.data.size() + 4 * part->count > (64u << 20))
                return false;
            for (unsigned i = 0; i < part->count * 2; ++i) {
                auto sample = part->interleaved[i];
                if (!isfinite(sample))
                    return false;
                auto pcm = uint16_t(int16_t(clamp(sample, -1.f, 1.f) * 32767));
                out.data.push_back(u8(pcm));
                out.data.push_back(u8(pcm >> 8));
            }
        }
        out.wav = 0;
        out.wavSize = u32(out.data.size());
        return out.wavSize && plm_has_ended(src.get());
    }
    unsigned measure() {
        if (!decoder)
            return 0;
        unsigned frames = 0;
        while (auto f = plm_decode_video(decoder.get())) {
            if (f->width != frame.w || f->height != frame.h || ++frames > 60000)
                return 0;
        }
        if (!plm_has_ended(decoder.get()))
            return 0;
        if (sound) {
            Vorbis lib;
            Track out(lib);
            if (!audio(out))
                return 0;
        }
        return frames;
    }
};
} // namespace winters
