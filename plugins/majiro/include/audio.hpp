#pragma once
#include "audio_state.hpp"
#include "../../shared/runtime/sound.hpp"

namespace ocha::majiro {
struct Channel : Track {
    using Track::Track;
    bool paused = false;
    float pan = 0;
    u32 remaining = 0, duration = 0;

    bool open(const Resources &arc, const string &name, bool repeat) {
        if (!name.ends_with(".wav") && !name.ends_with(".ogg"))
            return Track::open(arc, name, repeat);
        auto file = arc.find(name);
        if (!file)
            return false;
        // The two encodings of the same stem can contain different samples.
        Resources single;
        single.put(name, *file);
        return Track::open(single, name.substr(0, name.size() - 4), repeat);
    }
    void adjust(const Cue &cue, int master) {
        pan = cue.balance * .001f;
        level = (cue.volume * master) / 1000000.f;
        paused = cue.paused;
        if (cue.action == Cue::Fade)
            remaining = duration = u32(cue.fadeMs) * 48;
    }
    bool mix(float *out, int count, float gain) {
        if (paused)
            return true;
        if (!duration && pan == 0)
            return Track::mix(out, count, gain);
        float left = gain * min(1.f, 1.f - pan);
        float right = gain * min(1.f, 1.f + pan);
        while (count > 0) {
            float pcm[512]{};
            int n = min(count, 256);
            if (duration)
                n = min(n, int(remaining));
            if (!n)
                return false;
            bool live = Track::mix(pcm, n, 1.f);
            for (int j = 0; j < n; ++j) {
                float v = duration ? float(remaining--) / duration : 1.f;
                out[2 * j] += pcm[2 * j] * v * left;
                out[2 * j + 1] += pcm[2 * j + 1] * v * right;
            }
            if (!live || (duration && !remaining))
                return false;
            count -= n;
            out += 2 * n;
        }
        return true;
    }
};

struct Mixer : SoundMixer<AudioState::voices + AudioState::voiceCount, Channel> {
    // Decode a replacement before locking. The output thread can finish
    // its block while the archive is being read on the game thread.
    bool apply(const Archive &arc, const AudioState &commands, bool restore) {
        bool ok = true;
        for (size_t i = 0; i < commands.buses.size(); ++i) {
            auto &cue = commands.buses[i];
            const bool reset = restore || cue.action == Cue::Play || cue.action == Cue::Stop;
            if (!reset && !cue.changed && cue.action != Cue::Fade)
                continue;
            unique_ptr<Channel> replacement;
            if (reset && !cue.file.empty() &&
                (!restore || i < 2 || cue.loop || cue.action == Cue::Play)) {
                replacement = make_unique<Channel>(lib);
                if (i >= AudioState::voices)
                    replacement->group = 1;
                if (!replacement->open(arc, cue.file, cue.loop)) {
                    replacement.reset();
                    ok = false;
                }
            }
            lock_guard guard(lock);
            if (reset)
                tracks[i].swap(replacement);
            if (!i && (reset || cue.action == Cue::Fade))
                currentMusic = tracks[i] ? cue.file : string{};
            if (tracks[i])
                tracks[i]->adjust(cue, commands.master[AudioState::group(i)]);
        }
        return ok;
    }
};
} // namespace ocha::majiro
