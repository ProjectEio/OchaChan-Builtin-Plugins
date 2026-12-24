#pragma once
#include <atomic>
#ifdef __ANDROID__
#include <aaudio/AAudio.h>
#include <pthread.h>
#include <time.h>
#endif

namespace ocha::runtime {
#ifdef __ANDROID__
// A writer may be stopped while the Android audio queue is full. Keep the
// unwritten tail, and check cancellation between nonblocking device writes.
// The owning thread can then join the writer before closing the stream.
template <class Active>
aaudio_result_t writeStereo(AAudioStream *device, const float *samples, int frames, Active active) {
    int sent = 0;
    while (sent < frames && active()) {
        auto n = AAudioStream_write(device, samples + 2 * sent, frames - sent, 0);
        if (n < 0)
            return n;
        if (!n) {
            constexpr timespec pause{0, 2000000};
            nanosleep(&pause, nullptr);
        }
        sent += n;
    }
    return AAUDIO_OK;
}
#endif

// Own the Android output queue only while a surface can consume the result.
// Decoders, voice priorities and bus routing stay with the individual mixer.
template <class Mixer> class StereoOutput {
#ifdef __ANDROID__
    AAudioStream *stream = nullptr;
    pthread_t thread{};
    Mixer *source = nullptr;
    bool running = false, reported = false;
    std::atomic<bool> stopping{false}, failed{false};

    static void *pump(void *context) {
        auto &out = *static_cast<StereoOutput *>(context);
        auto active = [&] { return !out.stopping.load(); };
        while (active()) {
            float samples[1920]{};
            out.source->mix(samples, 960);
            if (writeStereo(out.stream, samples, 960, active) < 0) {
                out.failed = true;
                break;
            }
        }
        return nullptr;
    }
    bool open(Mixer &mixer) {
        AAudioStreamBuilder *builder = nullptr;
        if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK)
            return false;
        AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
        AAudioStreamBuilder_setChannelCount(builder, 2);
        AAudioStreamBuilder_setSampleRate(builder, 48000);
        auto status = AAudioStreamBuilder_openStream(builder, &stream);
        AAudioStreamBuilder_delete(builder);
        if (status != AAUDIO_OK || !stream || AAudioStream_requestStart(stream) != AAUDIO_OK)
            return false;
        stopping = false;
        source = &mixer;
        running = pthread_create(&thread, nullptr, pump, this) == 0;
        return running;
    }
#endif

  public:
    StereoOutput() = default;
    StereoOutput(const StereoOutput &) = delete;
    StereoOutput &operator=(const StereoOutput &) = delete;
    ~StereoOutput() { close(); }
    // Queried by the owning thread when auto advance waits for a voice.
    // A queued track cannot finish while there is no output consumer.
    bool active() const {
#ifdef __ANDROID__
        return running && !failed && !stopping;
#else
        return false;
#endif
    }
    void close() {
#ifdef __ANDROID__
        stopping = true;
        if (running) {
            pthread_join(thread, nullptr);
            running = false;
        }
        if (stream) {
            AAudioStream_requestStop(stream);
            AAudioStream_close(stream);
            stream = nullptr;
        }
        source = nullptr;
        failed = reported = false;
#endif
    }
    // One notification per failure. A new surface or resume retries the device.
    bool update([[maybe_unused]] Mixer &mixer, [[maybe_unused]] bool visible) {
#ifdef __ANDROID__
        if (!visible) {
            close();
            return true;
        }
        if (reported)
            return true;
        if (!failed && (running || !mixer.hasAudio() || open(mixer)))
            return true;
        close();
        reported = true;
        return false;
#else
        return true;
#endif
    }
};
} // namespace ocha::runtime
