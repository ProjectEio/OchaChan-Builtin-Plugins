#pragma once
#include "presentation.hpp"
#include "runtime/sound.hpp"

namespace taskforce {
struct Stream {
    Channel channel;
    Vorbis *lib = nullptr;
    stb_vorbis *decoder = nullptr;
    Bytes bytes;
    Info info{Medium::Audio};
    array<float, 4096> samples{};
    u32 base = 0, available = 0;
    double cursor = 0;
    Stream() = default;
    Stream(const Stream &) = delete;
    ~Stream() {
        if (decoder)
            lib->close(decoder);
    }
    bool open(const Assets &game, Vorbis &vorbis, const Channel &src) {
        const auto *metadata = game.inspect(src.file, Medium::Audio);
        if (!metadata)
            return false;
        info = *metadata;
        channel = src;
        lib = &vorbis;
        bytes = game.files.at(src.file).read();
        if (bytes.empty())
            return false;
        if (!info.bits) {
            if (!lib->open)
                return false;
            decoder = lib->open(bytes.data(), int(bytes.size()), nullptr, nullptr);
            if (!decoder)
                return false;
            auto desc = lib->info(decoder);
            if (desc.channels != int(info.channels) || desc.sample_rate != info.rate)
                return false;
        }
        return info.frames && u32(channel.loopSample) < info.frames;
    }
    bool seek(u32 sample) {
        if (sample >= info.frames)
            return false;
        cursor = sample;
        if (!decoder)
            return true;
        if (!lib->rewind(decoder))
            return false;
        base = available = 0;
        return fill(sample);
    }
    bool fill(u32 sample) {
        if (!decoder)
            return sample < info.frames;
        while (sample >= base + available) {
            base += available;
            int got =
                lib->samples(decoder, int(info.channels), samples.data(), int(samples.size()));
            if (got <= 0)
                return false;
            available = u32(got);
        }
        return sample >= base;
    }
    float pcm(u32 sample, u32 ch) const {
        ch = info.channels == 1 ? 0 : ch;
        if (decoder)
            return samples[size_t(sample - base) * info.channels + ch];
        size_t index = size_t(sample) * info.channels + ch;
        auto p = bytes.data() + info.offset;
        if (info.bits == 8)
            return (int(p[index]) - 128) / 128.f;
        return int16_t(le16(p + index * 2)) / 32768.f;
    }
    bool mix(float *out, unsigned frames, float gain, float &peak) {
        for (unsigned i = 0; i < frames; ++i) {
            if (cursor >= info.frames) {
                double excess = cursor - info.frames;
                if (!channel.repeat || !seek(u32(channel.loopSample)))
                    return false;
                cursor += fmod(excess, double(info.frames - channel.loopSample));
            }
            u32 sample = u32(cursor);
            if (!fill(sample))
                return false;
            float left = pcm(sample, 0), right = pcm(sample, 1);
            double f = cursor - sample;
            if (f > 0 && sample + 1 < info.frames && (!decoder || sample + 1 < base + available)) {
                left += float(f) * (pcm(sample + 1, 0) - left);
                right += float(f) * (pcm(sample + 1, 1) - right);
            }
            peak = max(peak, max(abs(left), abs(right)));
            out[2 * i] += left * gain;
            out[2 * i + 1] += right * gain;
            cursor += info.rate / 48000.;
        }
        return true;
    }
};
struct Mixer {
    Vorbis lib;
    mutex lock;
    array<unique_ptr<Stream>, 9> tracks;
    array<u32, 9> sequence{};
    atomic<bool> closed{false}, paused{false};
    atomic<float> speech{0};
    array<float, 3> volume{.45f, 1.f, .68f};
#ifdef __ANDROID__
    AAudioStream *device = nullptr;
    pthread_t thread{};
    bool running = false;
    static void *pump(void *arg) {
        Mixer &out = *static_cast<Mixer *>(arg);
        while (!out.closed.load()) {
            float block[1920]{};
            out.mix(block, 960);
            for (int pos = 0; pos < 960 && !out.closed.load();) {
                int n = AAudioStream_write(out.device, block + 2 * pos, 960 - pos, 100000000);
                if (n < 0)
                    return nullptr;
                pos += n;
            }
        }
        return nullptr;
    }
#endif
    void start(ocha_session env) {
        lib.load(env);
        closed = false;
        paused = false;
#ifdef __ANDROID__
        AAudioStreamBuilder *builder = nullptr;
        if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK)
            return;
        AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
        AAudioStreamBuilder_setSampleRate(builder, 48000);
        AAudioStreamBuilder_setChannelCount(builder, 2);
        auto status = AAudioStreamBuilder_openStream(builder, &device);
        AAudioStreamBuilder_delete(builder);
        if (status == AAUDIO_OK && AAudioStream_requestStart(device) == AAUDIO_OK)
            running = pthread_create(&thread, nullptr, pump, this) == 0;
#endif
    }
    void mix(float *samples, unsigned frames) {
        if (paused)
            return;
        lock_guard<mutex> guard(lock);
        float voice = 0;
        for (size_t bus = 0; bus < tracks.size(); ++bus) {
            if (!tracks[bus])
                continue;
            float peak = 0;
            if (!tracks[bus]->mix(samples, frames, volume[bus == 0 ? 0 : bus <= 2 ? 1 : 2], peak))
                tracks[bus].reset();
            if (bus == 1 || bus == 2)
                voice = max(voice, peak);
        }
        speech = voice;
        for (unsigned i = 0; i < 2 * frames; ++i)
            samples[i] = clamp(samples[i], -1.f, 1.f);
    }
    bool sync(const Presentation &vm, bool restore = false) {
        for (size_t bus = 0; bus < vm.audio.size(); ++bus) {
            auto &src = vm.audio[bus];
            if (!restore && sequence[bus] == src.sequence)
                continue;
            unique_ptr<Stream> next;
            if (!src.file.empty()) {
                next = make_unique<Stream>();
                if (!next->open(*vm.game, lib, src))
                    return false;
                if (restore) {
                    auto frame = u64(max(0., vm.time - src.since) * next->info.rate / 1000.);
                    if (frame >= next->info.frames) {
                        if (!src.repeat)
                            next.reset();
                        else
                            frame = src.loopSample +
                                    (frame - src.loopSample) % (next->info.frames - src.loopSample);
                    }
                    if (next && frame && !next->seek(u32(frame)))
                        return false;
                }
            }
            lock_guard<mutex> guard(lock);
            sequence[bus] = src.sequence;
            tracks[bus].swap(next);
        }
        return true;
    }
    void stop(ocha_session env) {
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
        for (auto &track : tracks)
            track.reset();
        sequence = {};
        speech = 0;
        if (lib.handle)
            ocha_lib_close(env, lib.handle);
        lib = {};
    }
};
} // namespace taskforce
