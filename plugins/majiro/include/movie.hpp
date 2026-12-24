#pragma once
#include "script.hpp"
#include "../../shared/media_api.h"
#include "../../shared/runtime/native_output.hpp"
#include "../../shared/runtime/stage.hpp"
#include "../../shared/runtime/stereo.hpp"
#include <deque>
#include <mutex>

namespace ocha::majiro {

// The VM owns play/wait/stop. This object owns only the presentation of
// one command. Its private decoder never receives a script-supplied OS path.
struct Movie {
    runtime::Builtin decoder;
    decltype(&ocha_media_open) openFile = nullptr;
    decltype(&ocha_media_select) selectTrack = nullptr;
    decltype(&ocha_media_next) readFrame = nullptr;
    decltype(&ocha_media_close) closeFile = nullptr;
    void *stream = nullptr, *audio = nullptr;
    OchaMediaFrame pending{};
    bool eof = false, dirty = false, audioEof = true;
    double clock = 0, end = 0, last = -1, audioEnd = 0;
    u32 texture = 0, width = 0, height = 0;
    vector<u32> pixels;
    struct Block {
        u64 start;
        vector<int16_t> pcm;
        u64 end() const { return start + pcm.size() / 2; }
    };
    mutex lock;
    deque<Block> samples;
    float gain = 1;
    u64 cursor = 0;
    runtime::StereoOutput<Movie> output;

    Movie() = default;
    Movie(const Movie &) = delete;
    ~Movie() { close(); }
    bool load(ocha_session env) {
        if (openFile && selectTrack && readFrame && closeFile)
            return true;
#ifdef _WIN32
        constexpr auto name = "/majiro_media.dll";
#else
        constexpr auto name = "/libmajiro_media.so";
#endif
        string base = ocha_plugin_dir(env);
        if (base.empty() || !decoder.open(env, (base + name).c_str()))
            return false;
        return decoder.bind(openFile, "ocha_media_open") &&
               decoder.bind(selectTrack, "ocha_media_select") &&
               decoder.bind(readFrame, "ocha_media_next") &&
               decoder.bind(closeFile, "ocha_media_close");
    }
    bool start(ocha_session env, const Archive &arc, const MovieCommand &cmd, float level) {
        auto file = arc.find(cmd.name);
        auto format = Archive::movieFormat(cmd.name);
        if (stream || !format || !file || file->offset || file->archiveVersion || !load(env))
            return false;
        stream = openFile(file->path.c_str(), format);
        if (!stream)
            return false;
        unsigned tracks = selectTrack(stream, OCHA_MEDIA_VIDEO);
        if (!(tracks & OCHA_MEDIA_VIDEO)) {
            close();
            return false;
        }
        // ASF and MPEG-PS packets can lead or trail the corresponding picture
        // by seconds. Give the audio reader its own file cursor rather than
        // buffering dozens of uncompressed video frames.
        if (tracks & OCHA_MEDIA_AUDIO) {
            audio = openFile(file->path.c_str(), format);
            if (!audio || !(selectTrack(audio, OCHA_MEDIA_AUDIO) & OCHA_MEDIA_AUDIO)) {
                close();
                return false;
            }
            audioEof = false;
        }
        gain = clamp(level, 0.f, 1.f) * (cmd.volume / 1000.f);
        return true;
    }
    void release(Stage &stage) {
        if (texture && stage.makeCurrent())
            stage.deleteTexture(texture);
        texture = 0;
    }
    void close() {
        output.close();
        if (stream)
            closeFile(stream);
        if (audio)
            closeFile(audio);
        stream = audio = nullptr;
        pixels.clear();
        samples.clear();
        cursor = 0;
        pending = {};
        dirty = eof = false;
        audioEof = true;
        width = height = 0;
        clock = end = audioEnd = 0;
        last = -1;
    }
    void stop(Stage &stage) {
        release(stage);
        close();
    }
    bool hasAudio() {
        lock_guard guard(lock);
        return gain > 0 && !samples.empty();
    }
    void mix(float *out, int count) {
        lock_guard guard(lock);
        auto limit = cursor + count;
        for (auto &b : samples) {
            if (b.start >= limit)
                break;
            u64 at = max(cursor, b.start), stop = min(limit, b.end());
            for (u64 i = at; i < stop; ++i)
                for (int c = 0; c < 2; ++c)
                    out[2 * (i - cursor) + c] = b.pcm[2 * (i - b.start) + c] * (gain / 32768.f);
        }
        cursor = limit;
    }
    void suspend() {
        output.close();
        lock_guard guard(lock);
        cursor = u64(clock * 48000);
    }
    bool queue(const OchaMediaFrame &block) {
        if (!block.samples || !block.count || block.count > 48000 * 2 || !isfinite(block.time) ||
            block.time < 0 || block.time > 24 * 3600)
            return false;
        u64 at = u64(llround(block.time * 48000));
        lock_guard guard(lock);
        if (samples.size() >= 1024)
            return false;
        if (!samples.empty()) {
            // Container timestamps may be rounded to milliseconds.
            auto prev = samples.back().end();
            if (at < prev + 96 && prev < at + 96)
                at = prev;
            if (at < samples.back().start)
                return false;
        }
        samples.push_back({at, {block.samples, block.samples + 2 * block.count}});
        audioEnd = samples.back().end() / 48000.;
        end = max(end, audioEnd);
        return true;
    }
    // The decoder borrows frame pointers until the next call. Retain the
    // displayed pixels across surface changes and only one future picture.
    bool advance(Stage &stage, double dt) {
        if (!stream || !isfinite(dt) || dt < 0)
            return false;
        clock += min(dt, .25);
        {
            lock_guard guard(lock);
            auto now = u64(clock * 48000);
            while (!samples.empty() && samples.front().end() <= now)
                samples.pop_front();
            if (cursor + 4800 < now)
                cursor = now;
        }
        while (!audioEof && audioEnd < clock + .25) {
            OchaMediaFrame block{};
            int rc = readFrame(audio, &block);
            if (rc < 0 || (rc > 0 && !queue(block)))
                return false;
            audioEof = !rc;
        }
        for (unsigned i = 0; !eof && i < 1024; ++i) {
            if (!pending.rgba) {
                int rc = readFrame(stream, &pending);
                if (rc < 0)
                    return false;
                if (!rc) {
                    eof = true;
                    return last >= 0;
                }
                if (!isfinite(pending.time) || pending.time < 0 || pending.time > 24 * 3600)
                    return false;
                if (!pending.rgba || !pending.width || !pending.height ||
                    u64(pending.width) * pending.height > 16777216)
                    return false;
            }
            if (pending.time > clock)
                return true;
            if (width != pending.width || height != pending.height)
                release(stage);
            width = pending.width;
            height = pending.height;
            pixels.assign(pending.rgba, pending.rgba + size_t(width) * height);
            dirty = true;
            double duration = last >= 0 ? clamp(pending.time - last, .001, 1.) : 1. / 30;
            last = pending.time;
            end = max(end, last + duration);
            pending = {};
        }
        return eof;
    }
    bool done() const { return eof && audioEof && clock >= end; }
    bool draw(Stage &stage, const Player &p) {
        if (pixels.empty())
            return true;
        if (!texture)
            texture = stage.uploadTexture(pixels.data(), width, height);
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
        else if (dirty) {
            glBindTexture(GL_TEXTURE_2D, texture);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE,
                            pixels.data());
        }
#endif
        if (!texture)
            return false;
        dirty = false;
        auto &cmd = p.movie;
        float sx = 1280.f / p.width, sy = 720.f / p.height;
        stage.drawQuad(texture, cmd.x * sx, cmd.y * sy, cmd.w * sx, cmd.h * sy, 0xffffffff, false);
        return true;
    }
};
} // namespace ocha::majiro
