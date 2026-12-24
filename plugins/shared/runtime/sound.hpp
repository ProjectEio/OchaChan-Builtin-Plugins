#pragma once
#include "resources.hpp"
#include <atomic>
#include <memory>
#include <mutex>
#include "stereo.hpp"
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"
#undef STB_VORBIS_HEADER_ONLY

namespace ocha::playback {
struct Vorbis {
    void *handle = nullptr;
    decltype(&stb_vorbis_open_memory) open = nullptr;
    decltype(&stb_vorbis_close) close = nullptr;
    decltype(&stb_vorbis_get_info) info = nullptr;
    decltype(&stb_vorbis_seek_start) rewind = nullptr;
    decltype(&stb_vorbis_get_samples_float_interleaved) samples = nullptr;
    void load(ocha_session h) {
        handle = ocha_lib_open(h, "vorbis");
        if (!handle)
            return;
        auto get = [&](const char *s) { return ocha_lib_sym(h, handle, s); };
        open = reinterpret_cast<decltype(open)>(get("stb_vorbis_open_memory"));
        close = reinterpret_cast<decltype(close)>(get("stb_vorbis_close"));
        info = reinterpret_cast<decltype(info)>(get("stb_vorbis_get_info"));
        rewind = reinterpret_cast<decltype(rewind)>(get("stb_vorbis_seek_start"));
        samples =
            reinterpret_cast<decltype(samples)>(get("stb_vorbis_get_samples_float_interleaved"));
        if (!samples || !close || !info || !rewind)
            open = nullptr;
    }
};

// Retain compressed music and decode a small block at a time. All decoding
// and resampling runs on the dedicated output thread, outside real-time callbacks.
struct Track {
    Vorbis &lib;
    Bytes data;
    stb_vorbis *ogg = nullptr;
    u32 channels = 0, rate = 0, wav = 0, wavSize = 0, frames = 0;
    float pcm[4096]{};
    double cursor = 0;
    // Absolute PCM frame at which looping Vorbis playback resumes.
    u32 loopStart = 0;
    bool loop = false;
    // Independent envelopes for simultaneous tracks sharing a mixer group.
    float level = 1.f;
    int group = -1;
    explicit Track(Vorbis &v) : lib(v) {}
    ~Track() {
        if (ogg)
            lib.close(ogg);
    }
    bool open(const Resources &arc, const string &name, bool repeat) {
        loop = repeat;
        data = arc.read(name + ".ogg");
        if (!data.empty() && lib.open) {
            ogg = lib.open(data.data(), int(data.size()), nullptr, nullptr);
            if (!ogg)
                return false;
            auto meta = lib.info(ogg);
            channels = meta.channels;
            rate = meta.sample_rate;
        } else {
            data = arc.read(name + ".wav");
            if (data.size() < 44 || memcmp(data.data(), "RIFF", 4) ||
                memcmp(data.data() + 8, "WAVE", 4))
                return false;
            for (size_t i = 12; i + 8 <= data.size();) {
                auto p = data.data() + i;
                u32 size = le(p + 4);
                if (size > data.size() - i - 8)
                    return false;
                if (!memcmp(p, "fmt ", 4) && size >= 16 && le16(p + 8) == 1 && le16(p + 22) == 16) {
                    channels = le16(p + 10);
                    rate = le(p + 12);
                }
                if (!memcmp(p, "data", 4)) {
                    wav = u32(i + 8);
                    wavSize = size;
                    break;
                }
                i += 8 + size + (size & 1);
            }
            if (!wavSize)
                return false;
        }
        return channels >= 1 && channels <= 2 && rate >= 8000 && rate <= 192000;
    }
    bool skipFrames(u32 count) {
        if (!ogg || !channels) return false;
        while (count) {
            int wanted = int(min(count, u32(size(pcm)) / channels));
            int got = lib.samples(ogg, int(channels), pcm, wanted * int(channels));
            if (got <= 0 || got > wanted) return false;
            count -= u32(got);
        }
        return true;
    }
    bool refill() {
        cursor -= frames;
        if (ogg) {
            int n = lib.samples(ogg, int(channels), pcm, 4096);
            if (!n && loop && lib.rewind(ogg) && skipFrames(loopStart))
                n = lib.samples(ogg, int(channels), pcm, 4096);
            if (n <= 0)
                return false;
            frames = u32(n);
        } else {
            if (loop)
                cursor -= int(cursor);
            frames = wavSize / (2 * channels);
            if (!frames)
                return false;
        }
        return true;
    }
    bool mix(float *output, int length, float gain) {
        for (int i = 0; i < length; ++i) {
            while (cursor >= frames) {
                if (frames && !ogg && !loop)
                    return false;
                if (!refill())
                    return false;
            }
            for (u32 ch = 0; ch < 2; ++ch) {
                u32 j = u32(cursor) * channels + (channels == 2 ? ch : 0);
                float s = ogg ? pcm[j] : int16_t(le16(&data[wav + 2 * j])) / 32768.f;
                output[2 * i + ch] += gain * s;
            }
            cursor += double(rate) / 48000;
        }
        return true;
    }
};

template <size_t Slots, class Stream = Track> struct SoundMixer {
    static_assert(Slots >= 3);
    Vorbis lib;
    mutex lock;
    unique_ptr<Stream> tracks[Slots];
    float volume[3] = {0.36f, 1.0f, 0.65f};
    string currentMusic;
    bool playing = false;
    runtime::StereoOutput<SoundMixer> device;
    bool hasAudio() {
        lock_guard<mutex> guard(lock);
        return playing && any_of(begin(tracks), end(tracks), [](auto &t) { return bool(t); });
    }
    bool audible() {
        lock_guard<mutex> guard(lock);
        return playing && any_of(begin(volume), end(volume), [](float v) { return v > 0; });
    }
    void update(ocha_session env, bool attached) {
        // Closing the device joins the audio thread, which takes lock in mix().
        // Always release it before entering the platform audio callback.
        if (!device.update(*this, attached && audible()))
            ocha_notify(env, OCHA_NOTICE_MESSAGE, "无法打开或写入 Android 音频设备");
    }
    void mix(float *out, int length) {
        lock_guard<mutex> guard(lock);
        if (!playing)
            return;
        for (int i = 0; i < int(size(tracks)); ++i) {
            auto &track = tracks[i];
            if (!track)
                continue;
            int group = track->group >= 0 && track->group < 3 ? track->group : min(i, 2);
            if (!track->mix(out, length, volume[group] * track->level))
                track.reset();
        }
        for (int i = 0; i < 2 * length; ++i)
            out[i] = clamp(out[i], -1.f, 1.f);
    }
    void start(ocha_session h) {
        lib.load(h);
        playing = true;
    }
    void pause(bool paused) {
        if (paused)
            device.close();
        lock_guard<mutex> guard(lock);
        playing = !paused;
    }
    void stop(ocha_session h) {
        device.close();
        for (auto &t : tracks)
            t.reset();
        currentMusic.clear();
        if (lib.handle)
            ocha_lib_close(h, lib.handle);
        lib = {};
        playing = false;
    }
    void play(const Resources &arc, int bus, const string &name, bool repeat = false) {
        if (bus < 0 || bus >= int(size(tracks))) return;
        if (bus == 0 && currentMusic == name)
            return;
        unique_ptr<Stream> track;
        if (!name.empty()) {
            track = make_unique<Stream>(lib);
            if (!track->open(arc, name, bus == 0 || repeat))
                track.reset();
        }
        if (bus == 0)
            currentMusic = name;
        lock_guard<mutex> guard(lock);
        tracks[bus].swap(track);
    }
};
using Sound = SoundMixer<6>;
} // namespace ocha::playback
