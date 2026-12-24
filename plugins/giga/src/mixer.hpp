#pragma once
#include "runtime/sound.hpp"
namespace giga {
struct AudioTrack : Track {
    using Track::Track;
    u32 ramp = 0, position = 0;
    float start = 1;
    bool outgoing = false;
    float gain() const {
        if (!ramp)
            return 1;
        float value = float(position) / float(ramp);
        return outgoing ? start * (1.f - value) : value;
    }
    bool mix(float *out, int length, float volume) {
        while (ramp && length > 0) {
            int size = min(length, int(min(48u, ramp - position)));
            if (!Track::mix(out, size, volume * gain()))
                return false;
            position += size;
            out += size * 2;
            length -= size;
            if (position == ramp) {
                if (outgoing)
                    return false;
                ramp = position = 0;
            }
        }
        return length == 0 || Track::mix(out, length, volume);
    }
};
struct Mixer : SoundMixer<12, AudioTrack> {
    void set(const Resources &arc, int bus, const string &file, int ms) {
        if (bus == 0 && currentMusic == file)
            return;
        unique_ptr<AudioTrack> audio;
        if (!file.empty()) {
            audio = make_unique<AudioTrack>(lib);
            if (!audio->open(arc, file, bus == 0))
                return;
            audio->ramp = 48u * u32(ms);
            audio->group = min(2, bus);
        }
        if (bus == 0)
            currentMusic = file;
        lock_guard<mutex> guard(lock);
        auto &active = tracks[bus], &old = tracks[bus + 6];
        old.reset();
        if (active && ms) {
            old = std::move(active);
            old->start = old->gain();
            old->ramp = 48u * u32(ms);
            old->position = 0;
            old->outgoing = true;
        }
        active = std::move(audio);
    }
};
} // namespace giga
