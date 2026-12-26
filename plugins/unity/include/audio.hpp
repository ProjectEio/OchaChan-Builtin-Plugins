#pragma once
#include "io.hpp"
#include <atomic>
#include <cmath>
#include <mutex>

#ifdef __ANDROID__
#include "runtime/stereo.hpp"
#include <chrono>
#include <thread>
#endif

namespace ocha::unity {

struct AudioRef {
    const char *file = nullptr;
    u64 offset = 0;
    u32 size = 0;
    u32 channels = 0;
    u32 sampleRate = 0;
    float lengthSec = 0.0f;
    u32 loadType = 0;
};

struct Fsb5Sample {
    enum Mode : u32 {
        None = 0,
        Pcm8 = 1,
        Pcm16 = 2,
        Pcm24 = 3,
        Pcm32 = 4,
        PcmFloat = 5,
        Vorbis = 15,
    };

    Mode mode = Mode::None;
    u32 sampleRate = 48000;
    u32 channels = 1;
    u32 sampleCount = 0;
    u64 dataOffset = 0; // Absolute file offset where sample payload starts.
    u32 dataSize = 0;
    u32 vorbisCrc = 0;
};

inline u32 fsb5Freq(u32 idx) noexcept {
    static constexpr u32 kTable[11] = {
        4000, 8000, 11000, 11025, 16000, 22050, 24000, 32000, 44100, 48000, 96000};
    return idx < 11 ? kTable[idx] : 48000;
}

inline bool parseFsb5Header(const char *absFile, u64 fileOffset, Fsb5Sample &out) noexcept {
    out = Fsb5Sample{};
    u8 hdr[60]{};
    if (readFileAt(absFile, fileOffset, hdr, sizeof(hdr)) != static_cast<int>(sizeof(hdr)))
        return false;
    if (hdr[0] != 'F' || hdr[1] != 'S' || hdr[2] != 'B' || hdr[3] != '5')
        return false;
    const u32 numSamples = le(hdr + 8);
    const u32 shdrSize = le(hdr + 12);
    const u32 nhdrSize = le(hdr + 16);
    const u32 dataSize = le(hdr + 20);
    const u32 mode = le(hdr + 24);
    if (numSamples < 1 || shdrSize < 8)
        return false;

    u8 sampleMeta[128]{};
    const u32 metaRead = shdrSize < sizeof(sampleMeta) ? shdrSize : sizeof(sampleMeta);
    if (readFileAt(absFile, fileOffset + 60, sampleMeta, metaRead) < 8)
        return false;
    u64 val = 0;
    for (int i = 0; i < 8; ++i)
        val |= static_cast<u64>(sampleMeta[i]) << (i * 8);
    const bool extra = (val & 1u) != 0;
    const u32 freqIdx = static_cast<u32>((val >> 1) & 0xfu);
    const u32 channels = static_cast<u32>(((val >> 5) & 1u) + 1u);
    const u64 relDataOff = ((val >> 6) & 0x7ffffffull) * 16ull;
    const u32 samples = static_cast<u32>((val >> 34) & 0x3fffffffull);

    out.mode = static_cast<Fsb5Sample::Mode>(mode);
    out.sampleRate = fsb5Freq(freqIdx);
    out.channels = channels;
    out.sampleCount = samples;
    out.dataOffset = fileOffset + 60ull + shdrSize + nhdrSize + relDataOff;
    out.dataSize = dataSize;

    // Scan extra chunks for Vorbis CRC32 setup hash (chunk type 11) and custom frequency (type 2).
    if (extra) {
        u32 p = 8;
        while (p + 4 <= metaRead) {
            const u32 ev = le(sampleMeta + p);
            p += 4;
            const u32 etype = (ev >> 25) & 0x7fu;
            const u32 elen = (ev >> 1) & 0xffffffu;
            const bool more = (ev & 1u) != 0;
            if (etype == 2 && elen >= 4 && p + 4 <= metaRead)
                out.sampleRate = le(sampleMeta + p);
            else if (etype == 11 && elen >= 4 && p + 4 <= metaRead)
                out.vorbisCrc = le(sampleMeta + p);
            p += elen;
            if (!more)
                break;
        }
    }
    return true;
}

// Optional Vorbis decoder library loaded through OchaHost's system loader.
// Keeps unity.so free of hard-linked codec dependencies; PCM8/16/24/32/Float decode built-in.
struct VorbisDecoderLib {
    using DecodeFn = int (*)(const u8 *fsbPayload, u32 payloadSize, u32 vorbisCrc, u32 channels,
                             u32 sampleRate, float **outInterleavedPcm, u32 *outFrames);
    using FreeFn = void (*)(float *pcm);

    void *handle = nullptr;
    ocha_session owner = nullptr;
    DecodeFn decode = nullptr;
    FreeFn freePcm = nullptr;
    bool tried = false;

    bool ensure(ocha_session h) noexcept {
        if (decode && freePcm)
            return true;
        if (tried)
            return false;
        tried = true;
        void *mod = ocha_lib_open(h, "vorbis");
        if (!mod)
            return false;
        auto d = reinterpret_cast<DecodeFn>(ocha_lib_sym(h, mod, "ocha_fsb5_vorbis_decode"));
        auto f = reinterpret_cast<FreeFn>(ocha_lib_sym(h, mod, "ocha_fsb5_vorbis_free"));
        if (!d || !f) {
            ocha_lib_close(h, mod);
            return false;
        }
        handle = mod;
        owner = h;
        decode = d;
        freePcm = f;
        return true;
    }

    void unload() noexcept {
        ocha_lib_close(owner, handle);
        handle = nullptr;
        owner = nullptr;
        decode = nullptr;
        freePcm = nullptr;
        tried = false;
    }
};

struct DecodedSound {
    float *pcm = nullptr; // Interleaved stereo or mono float32 samples in [-1, 1].
    u32 frames = 0;
    u32 channels = 0;
    u32 sampleRate = 48000;

    void release() noexcept {
        std::free(pcm);
        pcm = nullptr;
        frames = 0;
        channels = 0;
    }
};

inline bool decodeFsb5Pcm(const char *absFile, const Fsb5Sample &s, DecodedSound &out) noexcept {
    out.release();
    if (!s.channels || s.channels > 2 || !s.dataSize || !s.sampleRate)
        return false;
    u32 bytesPerSample = 0;
    switch (s.mode) {
    case Fsb5Sample::Pcm8:
        bytesPerSample = 1;
        break;
    case Fsb5Sample::Pcm16:
        bytesPerSample = 2;
        break;
    case Fsb5Sample::Pcm24:
        bytesPerSample = 3;
        break;
    case Fsb5Sample::Pcm32:
    case Fsb5Sample::PcmFloat:
        bytesPerSample = 4;
        break;
    default:
        return false;
    }
    const u32 stride = bytesPerSample * s.channels;
    const u32 maxFrames = s.dataSize / stride;
    const u32 frames = (s.sampleCount > 0 && s.sampleCount <= maxFrames) ? s.sampleCount : maxFrames;
    if (!frames || frames > 48000u * 300u) // Cap 5 min PCM allocation for safety.
        return false;

    const u32 rawBytes = frames * stride;
    auto *raw = static_cast<u8 *>(std::malloc(rawBytes));
    if (!raw)
        return false;
    if (readFileAt(absFile, s.dataOffset, raw, rawBytes) != static_cast<int>(rawBytes)) {
        std::free(raw);
        return false;
    }
    auto *pcm = static_cast<float *>(std::malloc(frames * s.channels * sizeof(float)));
    if (!pcm) {
        std::free(raw);
        return false;
    }
    const u32 total = frames * s.channels;
    switch (s.mode) {
    case Fsb5Sample::Pcm8:
        for (u32 i = 0; i < total; ++i)
            pcm[i] = (static_cast<int>(raw[i]) - 128) / 128.0f;
        break;
    case Fsb5Sample::Pcm16:
        for (u32 i = 0; i < total; ++i) {
            const short v = static_cast<short>(le16(raw + i * 2u));
            pcm[i] = static_cast<float>(v) / 32768.0f;
        }
        break;
    case Fsb5Sample::Pcm24:
        for (u32 i = 0; i < total; ++i) {
            const u32 b = static_cast<u32>(raw[i * 3u]) |
                          (static_cast<u32>(raw[i * 3u + 1u]) << 8) |
                          (static_cast<u32>(raw[i * 3u + 2u]) << 16);
            const i32 v = (b & 0x800000u) ? static_cast<i32>(b | 0xff000000u) : static_cast<i32>(b);
            pcm[i] = static_cast<float>(v) / 8388608.0f;
        }
        break;
    case Fsb5Sample::Pcm32:
        for (u32 i = 0; i < total; ++i) {
            const i32 v = static_cast<i32>(le(raw + i * 4u));
            pcm[i] = static_cast<float>(v) / 2147483648.0f;
        }
        break;
    case Fsb5Sample::PcmFloat:
        std::memcpy(pcm, raw, total * sizeof(float));
        break;
    default:
        break;
    }
    std::free(raw);
    out.pcm = pcm;
    out.frames = frames;
    out.channels = s.channels;
    out.sampleRate = s.sampleRate;
    return true;
}

// 3-bus software mixer (BGM + 4x SE + Voice) backed by Android AAudio (headless stub on desktop).
struct AudioEngine {
    static constexpr int kSfxSlots = 4;
    static constexpr u32 kOutputRate = 48000;

    struct Channel {
        DecodedSound sound{};
        double cursor = 0.0;
        float volume = 1.0f;
        float targetVolume = 1.0f;
        float fadeRate = 0.0f; // <0 fades out to 0 and stops; >0 fades in to targetVolume.
        bool loop = false;
        bool active = false;
        u32 key = 0;
    };

    std::mutex mutex;
    Channel bgm{};
    Channel sfx[kSfxSlots]{};
    Channel voice{};
    VorbisDecoderLib vorbis{};

    std::atomic<float> masterVol{1.0f};
    std::atomic<float> bgmVol{1.0f};
    std::atomic<float> sfxVol{1.0f};
    std::atomic<float> voiceVol{1.0f};
    std::atomic<bool> paused{false};
    bool started = false;
    u32 playedCount = 0;

#ifdef __ANDROID__
    AAudioStream *stream = nullptr;
    std::atomic<bool> threadRun{false};
    std::thread audioThread{};

    // A single writer thread owns the AAudio output stream.
    void writerLoop() noexcept {
        static constexpr u32 kChunkFrames = 1024;
        float buf[kChunkFrames * 2u];
        while (threadRun.load(std::memory_order_relaxed) && stream) {
            if (paused.load(std::memory_order_relaxed)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                continue;
            }
            std::memset(buf, 0, sizeof(buf));
            mixInto(buf, kChunkFrames);
            auto active = [&] { return threadRun.load(std::memory_order_relaxed); };
            auto rc = ocha::runtime::writeStereo(stream, buf, kChunkFrames, active);
            if (rc < 0 && threadRun.load(std::memory_order_relaxed)) {
                if (rc == AAUDIO_ERROR_DISCONNECTED)
                    break;
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
        }
    }
#endif

    void mixChannel(Channel &c, float *out, u32 numFrames, float gain) noexcept {
        if (!c.active || !c.sound.pcm || !c.sound.frames)
            return;
        const double step = static_cast<double>(c.sound.sampleRate) / static_cast<double>(kOutputRate);
        const u32 ch = c.sound.channels;
        for (u32 i = 0; i < numFrames; ++i) {
            if (c.fadeRate < 0.0f) {
                c.volume += c.fadeRate / static_cast<float>(kOutputRate);
                if (c.volume <= 0.0f) {
                    c.volume = 0.0f;
                    c.active = false;
                    c.key = 0;
                    c.sound.release();
                    break;
                }
            } else if (c.fadeRate > 0.0f) {
                c.volume += c.fadeRate / static_cast<float>(kOutputRate);
                if (c.volume >= c.targetVolume) {
                    c.volume = c.targetVolume;
                    c.fadeRate = 0.0f;
                }
            }
            const u32 idx = static_cast<u32>(c.cursor);
            if (idx >= c.sound.frames) {
                if (c.loop) {
                    c.cursor = 0.0;
                    continue;
                }
                c.active = false;
                c.key = 0;
                c.sound.release();
                break;
            }
            const float v = c.volume * gain;
            const float l = c.sound.pcm[idx * ch] * v;
            const float r = c.sound.pcm[idx * ch + (ch > 1 ? 1u : 0u)] * v;
            out[i * 2u] += l;
            out[i * 2u + 1u] += r;
            c.cursor += step;
        }
    }

    void mixInto(float *out, u32 numFrames) noexcept {
        std::lock_guard<std::mutex> lock(mutex);
        const float m = masterVol.load(std::memory_order_relaxed);
        mixChannel(bgm, out, numFrames, m * bgmVol.load(std::memory_order_relaxed));
        const float sg = m * sfxVol.load(std::memory_order_relaxed);
        for (int i = 0; i < kSfxSlots; ++i)
            mixChannel(sfx[i], out, numFrames, sg);
        mixChannel(voice, out, numFrames, m * voiceVol.load(std::memory_order_relaxed));
        for (u32 i = 0; i < numFrames * 2u; ++i) {
            if (out[i] > 1.0f)
                out[i] = 1.0f;
            else if (out[i] < -1.0f)
                out[i] = -1.0f;
        }
    }

    void ensureStarted() noexcept {
        if (started)
            return;
        started = true;
#ifdef __ANDROID__
        AAudioStreamBuilder *builder = nullptr;
        if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK || !builder)
            return;
        AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
        AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
        AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
        AAudioStreamBuilder_setChannelCount(builder, 2);
        AAudioStreamBuilder_setSampleRate(builder, static_cast<int32_t>(kOutputRate));
        AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
        if (AAudioStreamBuilder_openStream(builder, &stream) == AAUDIO_OK && stream) {
            if (AAudioStream_requestStart(stream) == AAUDIO_OK) {
                threadRun.store(true, std::memory_order_relaxed);
                audioThread = std::thread(&AudioEngine::writerLoop, this);
            } else {
                AAudioStream_close(stream);
                stream = nullptr;
            }
        } else {
            stream = nullptr;
        }
        AAudioStreamBuilder_delete(builder);
#endif
    }

    void setPaused(bool value) noexcept {
        paused.store(value, std::memory_order_relaxed);
#ifdef __ANDROID__
        if (stream) {
            if (value)
                AAudioStream_requestPause(stream);
            else
                AAudioStream_requestStart(stream);
        }
#endif
    }

    void setVolumes(float master, float music, float se, float vox) noexcept {
        masterVol.store(master, std::memory_order_relaxed);
        bgmVol.store(music, std::memory_order_relaxed);
        sfxVol.store(se, std::memory_order_relaxed);
        voiceVol.store(vox, std::memory_order_relaxed);
    }

    bool decodeClip(ocha_session h, const AudioRef &ref, DecodedSound &out) noexcept {
        out.release();
        if (!ref.file || !*ref.file)
            return false;
        Fsb5Sample sample{};
        if (!parseFsb5Header(ref.file, ref.offset, sample))
            return false;
        if (sample.mode == Fsb5Sample::Vorbis) {
            if (!vorbis.ensure(h) || !sample.dataSize)
                return false;
            auto *payload = static_cast<u8 *>(std::malloc(sample.dataSize));
            if (!payload)
                return false;
            if (readFileAt(ref.file, sample.dataOffset, payload, sample.dataSize) !=
                static_cast<int>(sample.dataSize)) {
                std::free(payload);
                return false;
            }
            float *decoded = nullptr;
            u32 frames = 0;
            const int rc = vorbis.decode(payload, sample.dataSize, sample.vorbisCrc,
                                         sample.channels, sample.sampleRate, &decoded, &frames);
            std::free(payload);
            if (rc != 0 || !decoded || !frames)
                return false;
            auto *copy = static_cast<float *>(std::malloc(frames * sample.channels * sizeof(float)));
            if (!copy) {
                vorbis.freePcm(decoded);
                return false;
            }
            std::memcpy(copy, decoded, frames * sample.channels * sizeof(float));
            vorbis.freePcm(decoded);
            out.pcm = copy;
            out.frames = frames;
            out.channels = sample.channels;
            out.sampleRate = sample.sampleRate;
            return true;
        }
        return decodeFsb5Pcm(ref.file, sample, out);
    }

    void playBgm(ocha_session h, u32 key, const AudioRef *ref, float volume = 1.0f,
                 float fadeInSec = 0.0f) noexcept {
        if (!ref)
            return;
        ensureStarted();
        const float target = volume > 0.0f ? volume : 1.0f;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (bgm.active && bgm.key == key) {
                bgm.targetVolume = target;
                if (bgm.fadeRate < 0.0f) {
                    bgm.fadeRate = fadeInSec > 0.05f ? (target / fadeInSec) : 0.0f;
                    if (bgm.fadeRate == 0.0f) bgm.volume = target;
                }
                return;
            }
        }
        DecodedSound decoded{};
        if (!decodeClip(h, *ref, decoded))
            return;
        std::lock_guard<std::mutex> lock(mutex);
        bgm.sound.release();
        bgm.sound = decoded;
        bgm.cursor = 0.0;
        bgm.targetVolume = target;
        if (fadeInSec > 0.05f) {
            bgm.volume = 0.0f;
            bgm.fadeRate = target / fadeInSec;
        } else {
            bgm.volume = target;
            bgm.fadeRate = 0.0f;
        }
        bgm.loop = true;
        bgm.active = true;
        bgm.key = key;
        ++playedCount;
    }

    void stopBgm(float fadeSec = 0.0f) noexcept {
        std::lock_guard<std::mutex> lock(mutex);
        if (!bgm.active)
            return;
        if (fadeSec > 0.05f) {
            bgm.fadeRate = -bgm.volume / fadeSec;
        } else {
            bgm.active = false;
            bgm.key = 0;
            bgm.sound.release();
        }
    }

    void playSfx(ocha_session h, const AudioRef *ref, bool loop = false,
                 float volume = 1.0f) noexcept {
        if (!ref)
            return;
        ensureStarted();
        DecodedSound decoded{};
        if (!decodeClip(h, *ref, decoded))
            return;
        std::lock_guard<std::mutex> lock(mutex);
        int slot = 0;
        for (int i = 0; i < kSfxSlots; ++i) {
            if (!sfx[i].active) {
                slot = i;
                break;
            }
        }
        sfx[slot].sound.release();
        sfx[slot].sound = decoded;
        sfx[slot].cursor = 0.0;
        sfx[slot].volume = volume > 0.0f ? volume : 1.0f;
        sfx[slot].fadeRate = 0.0f;
        sfx[slot].loop = loop;
        sfx[slot].active = true;
        sfx[slot].key = 0;
        ++playedCount;
    }

    void stopSfx() noexcept {
        std::lock_guard<std::mutex> lock(mutex);
        for (int i = 0; i < kSfxSlots; ++i) {
            sfx[i].active = false;
            sfx[i].sound.release();
        }
    }

    void playVoice(ocha_session h, const AudioRef *ref, bool stopPrev = true,
                   float volume = 1.0f) noexcept {
        if (!ref)
            return;
        ensureStarted();
        DecodedSound decoded{};
        if (!decodeClip(h, *ref, decoded)) {
            if (stopPrev) {
                std::lock_guard<std::mutex> lock(mutex);
                voice.active = false;
                voice.sound.release();
            }
            return;
        }
        std::lock_guard<std::mutex> lock(mutex);
        voice.sound.release();
        voice.sound = decoded;
        voice.cursor = 0.0;
        voice.volume = volume > 0.0f ? volume : 1.0f;
        voice.fadeRate = 0.0f;
        voice.loop = false;
        voice.active = true;
        voice.key = 0;
        ++playedCount;
    }

    void stopVoice() noexcept {
        std::lock_guard<std::mutex> lock(mutex);
        voice.active = false;
        voice.sound.release();
    }

    void destroy() noexcept {
#ifdef __ANDROID__
        threadRun.store(false, std::memory_order_relaxed);
        if (stream)
            AAudioStream_requestStop(stream);
        if (audioThread.joinable())
            audioThread.join();
        if (stream) {
            AAudioStream_close(stream);
            stream = nullptr;
        }
#endif
        {
            std::lock_guard<std::mutex> lock(mutex);
            bgm.sound.release();
            bgm = Channel{};
            for (int i = 0; i < kSfxSlots; ++i) {
                sfx[i].sound.release();
                sfx[i] = Channel{};
            }
            voice.sound.release();
            voice = Channel{};
        }
        vorbis.unload();
        started = false;
        paused.store(false, std::memory_order_relaxed);
    }
};

} // namespace ocha::unity
