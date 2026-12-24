#pragma once
#include "presentation.hpp"
#include "runtime/sound.hpp"

namespace flyingshine {
struct Stream : Track {
    using Track::Track;
    unsigned remaining = 1, fadeIn = 0, fadeOut = 0, outLength = 0;
    float factor = 1;
    bool mix(float *out, int length, float gain) {
        if (!fadeIn && !fadeOut && remaining == 1)
            return Track::mix(out, length, gain);
        for (int i = 0; i < length; ++i) {
            if (fadeIn) {
                factor += (1 - factor) / fadeIn;
                --fadeIn;
            }
            float volume = gain * factor;
            if (fadeOut)
                volume *= float(fadeOut) / outLength;
            if (!Track::mix(out + 2 * i, 1, volume)) {
                if (remaining <= 1 || (ogg && !lib.rewind(ogg)))
                    return false;
                --remaining;
                frames = 0;
                cursor = 0;
                if (!Track::mix(out + 2 * i, 1, volume))
                    return false;
            }
            if (fadeOut && !--fadeOut)
                return false;
        }
        return true;
    }
};
struct Mixer : SoundMixer<8, Stream> {
    bool cue(const Program &p, int bus, const Presentation::Cue &c) {
        if (!c.dirty)
            return true;
        if (c.key.empty()) {
            lock_guard<mutex> guard(lock);
            auto &now = tracks[bus];
            if (bus == 0)
                currentMusic.clear();
            if (c.fade && now)
                now->fadeOut = now->outLength = unsigned(c.fade) * 12000u;
            else
                now.reset();
            return true;
        }
        auto next = make_unique<Stream>(lib);
        if (!next->open(p, c.key, c.loop))
            return false;
        next->remaining = unsigned(c.count);
        if (c.fade) {
            next->factor = 0;
            next->fadeIn = unsigned(c.fade) * 12000u;
        }
        lock_guard<mutex> guard(lock);
        if (bus == 0)
            currentMusic = c.key;
        tracks[bus] = std::move(next);
        return true;
    }
    void clear() {
        lock_guard<mutex> guard(lock);
        currentMusic.clear();
        for (auto &t : tracks)
            t.reset();
    }
};
} // namespace flyingshine
