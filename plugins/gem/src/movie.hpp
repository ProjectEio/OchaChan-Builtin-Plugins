#pragma once
#include "assets.hpp"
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
namespace gem {
struct Movie {
    struct Release {
        void operator()(plm_t *raw) const { plm_destroy(raw); }
    };
    using Decoder = unique_ptr<plm_t, Release>;
    Bytes data;
    Decoder video;
    Image image;
    int current = -1;
    double fps = 0;
    bool audio = false;
    bool open(const Entry &source) {
        data = source.read(128u << 20);
        if (data.size() < 24 || memcmp(data.data(), "\0\0\1\xba", 4))
            return false;
        video.reset(plm_create_with_memory(data.data(), data.size(), false));
        auto p = video.get();
        if (!p || plm_get_num_video_streams(p) != 1 || plm_get_num_audio_streams(p) > 1)
            return false;
        audio = plm_get_num_audio_streams(p) == 1;
        plm_set_audio_enabled(p, false);
        if (!plm_has_headers(p))
            return false;
        auto w = plm_get_width(p), h = plm_get_height(p);
        fps = plm_get_framerate(p);
        if (w <= 0 || h <= 0 || w > 2048 || h > 2048 || !(fps > 0 && fps <= 60))
            return false;
        image.w = w;
        image.h = h;
        image.rgba.assign(size_t(w) * h, 0xff000000);
        current = -1;
        return true;
    }
    bool frame(unsigned target, bool draw) {
        if (!video)
            return false;
        if (current > int(target)) {
            plm_rewind(video.get());
            current = -1;
        }
        while (current < int(target)) {
            auto p = plm_decode_video(video.get());
            if (!p || p->width != image.w || p->height != image.h)
                return false;
            ++current;
            if (draw && current == int(target))
                plm_frame_to_rgba(p, reinterpret_cast<u8 *>(image.rgba.data()), image.w * 4);
        }
        return true;
    }
    bool pcm(Track &track) {
        Decoder audioFile(plm_create_with_memory(data.data(), data.size(), false));
        if (!audioFile)
            return false;
        auto p = audioFile.get();
        plm_set_video_enabled(p, false);
        int rate = plm_get_samplerate(p);
        if (rate < 8000 || rate > 48000)
            return false;
        track.data.assign(44, 0);
        track.channels = 2;
        track.rate = rate;
        track.wav = 44;
        while (auto block = plm_decode_audio(p)) {
            if (block->count != PLM_AUDIO_SAMPLES_PER_FRAME || track.data.size() > 64u << 20)
                return false;
            for (unsigned j = 0; j < block->count * 2; ++j) {
                float value = block->interleaved[j];
                if (!isfinite(value))
                    return false;
                int16_t sample = int16_t(clamp(value, -1.f, 1.f) * 32767);
                track.data.push_back(u8(sample));
                track.data.push_back(u8(u32(sample) >> 8));
            }
        }
        track.wavSize = u32(track.data.size() - 44);
        return track.wavSize && plm_has_ended(p);
    }
    int duration() {
        if (!video)
            return 0;
        int frames = 0;
        while (frame(unsigned(frames), false)) {
            if (++frames > 60000)
                return 0;
        }
        if (!frames || !plm_has_ended(video.get()))
            return 0;
        if (audio) {
            Vorbis unused;
            Track channel(unused);
            if (!pcm(channel))
                return 0;
        }
        return int(ceil(1000 * frames / fps));
    }
};
} // namespace gem
