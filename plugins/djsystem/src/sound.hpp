#pragma once
#include "player.hpp"
#include <atomic>
#include <mutex>
#ifdef __ANDROID__
#include <aaudio/AAudio.h>
#include <pthread.h>
#endif
#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_SIMD
#define MINIMP3_IMPLEMENTATION
#include "../../../third_party/minimp3/minimp3.h"
namespace djsystem {

struct Track {
    Sound sound;
    Clip clip;
    Bytes bytes;
    mp3dec_t decoder{};
    array<mp3d_sample_t, MINIMP3_MAX_SAMPLES_PER_FRAME> samples{};
    u32 offset = 0, base = 0, available = 0;
    double position = 0;
    bool ended = false;
    void rewind() {
        position = 0;
        offset = clip.start;
        base = available = 0;
        mp3dec_init(&decoder);
    }
    bool fill(u32 frame) {
        if (clip.bits)
            return frame < clip.frames;
        while (frame >= base + available) {
            if (offset >= clip.limit)
                return false;
            mp3dec_frame_info_t info{};
            int n = mp3dec_decode_frame(&decoder, bytes.data() + offset, int(clip.limit - offset),
                                        samples.data(), &info);
            if (info.frame_bytes <= 0 || info.frame_offset != 0 ||
                u32(info.frame_bytes) > clip.limit - offset || n <= 0 ||
                u32(info.channels) != clip.channels || u32(info.hz) != clip.rate ||
                info.layer != 3 || n * info.channels > int(samples.size()))
                return false;
            offset += u32(info.frame_bytes);
            base += available;
            available = u32(n);
        }
        return frame >= base;
    }
    bool open(const Program &p, const Sound &src, double ms) {
        sound = src;
        clip = p.audio.at(sound.name);
        bytes = p.files.at(sound.name).read();
        if (clip.limit > bytes.size())
            return false;
        rewind();
        double seek = ms * .001 * clip.rate;
        if (seek >= clip.frames && !sound.loop) {
            ended = true;
            return true;
        }
        position = fmod(seek, double(clip.frames));
        return fill(u32(position));
    }
    float sample(u32 index, unsigned channel) const {
        channel = clip.channels == 1 ? 0 : channel;
        if (!clip.bits)
            return samples[(index - base) * clip.channels + channel] / 32768.f;
        size_t at = size_t(index) * clip.channels + channel;
        const auto *p = bytes.data() + clip.start;
        return clip.bits == 8 ? (int(p[at]) - 128) / 128.f : int16_t(le16(p + 2 * at)) / 32768.f;
    }
    bool mix(float *dst, unsigned count, float volume) {
        if (ended)
            return true;
        for (unsigned i = 0; i < count; ++i) {
            if (position >= clip.frames) {
                if (!sound.loop) {
                    ended = true;
                    return true;
                }
                double extra = fmod(position, double(clip.frames));
                rewind();
                position = extra;
            }
            u32 at = u32(position);
            if (!fill(at))
                return false;
            float fraction = float(position - at);
            for (unsigned c = 0; c < 2; ++c) {
                float value = sample(at, c);
                if (fraction > 0 && at + 1 < clip.frames &&
                    (clip.bits || at + 1 < base + available))
                    value += fraction * (sample(at + 1, c) - value);
                dst[2 * i + c] += value * volume;
            }
            position += clip.rate / 48000.;
        }
        return true;
    }
};

struct Mixer {
    mutex lock;
    map<int, unique_ptr<Track>> tracks;
    array<float, 3> volume{.45f, 1.f, .7f};
    atomic<bool> closed{false}, paused{false}, failed{false};
#ifdef __ANDROID__
    AAudioStream *device = nullptr;
    pthread_t thread{};
    bool running = false;
    static void *write(void *raw) {
        auto &m = *static_cast<Mixer *>(raw);
        while (!m.closed) {
            float out[1920]{};
            m.mix(out, 960);
            for (int at = 0; at < 960 && !m.closed;) {
                int n = AAudioStream_write(m.device, out + at * 2, 960 - at, 100000000);
                if (n < 0) {
                    m.failed = true;
                    return nullptr;
                }
                at += n;
            }
        }
        return nullptr;
    }
#endif
    void start() {
        closed = paused = failed = false;
#ifdef __ANDROID__
        AAudioStreamBuilder *b = nullptr;
        if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) {
            failed = true;
            return;
        }
        AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_FLOAT);
        AAudioStreamBuilder_setSampleRate(b, 48000);
        AAudioStreamBuilder_setChannelCount(b, 2);
        auto ok = AAudioStreamBuilder_openStream(b, &device);
        AAudioStreamBuilder_delete(b);
        if (ok == AAUDIO_OK && AAudioStream_requestStart(device) == AAUDIO_OK)
            running = pthread_create(&thread, nullptr, write, this) == 0;
        if (!running)
            failed = true;
#endif
    }
    void stop() {
        closed = true;
#ifdef __ANDROID__
        if (running) {
            pthread_join(thread, nullptr);
            running = false;
        }
        if (device) {
            AAudioStream_requestStop(device);
            AAudioStream_close(device);
            device = nullptr;
        }
#endif
        tracks.clear();
    }
    ~Mixer() { stop(); }
    void mix(float *out, unsigned count) {
        if (paused || failed)
            return;
        lock_guard<mutex> guard(lock);
        for (auto &[index, track] : tracks)
            if (!track->mix(out, count,
                            volume[index == Player::Music   ? 0
                                   : index == Player::Voice ? 1
                                                            : 2])) {
                failed = true;
                return;
            }
        for (size_t i = 0; i < 2ull * count; ++i)
            out[i] = clamp(out[i], -1.f, 1.f);
    }
    bool sync(const Player &vm, bool restore = false) {
        // The audio thread advances sample positions. Only the player changes
        // the collection of active channels and their event identifiers.
        map<int, unique_ptr<Track>> add;
        for (const auto &[bus, src] : vm.sounds) {
            auto it = tracks.find(bus);
            if (!restore && it != tracks.end() && it->second->sound.event == src.event)
                continue;
            auto track = make_unique<Track>();
            if (!track->open(*vm.game, src, max(0., vm.time - src.since)))
                return false;
            add.emplace(bus, std::move(track));
        }
        lock_guard<mutex> guard(lock);
        for (auto it = tracks.begin(); it != tracks.end();) {
            if (!vm.sounds.contains(it->first))
                it = tracks.erase(it);
            else
                ++it;
        }
        for (auto &[index, track] : add)
            tracks[index] = std::move(track);
        return true;
    }
};
} // namespace djsystem
