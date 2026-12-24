// Publisher trial regression. Inspect the installed files in place, without
// exporting any dialogue, frame data or audio.
#include "../plugins/den/src/media.hpp"
#include <cassert>
#include <iostream>

int main(int argc, char **argv) {
    using namespace den;
    assert(argc == 2);
    Media game;
    auto check = [&](bool ok) {
        if (!ok) {
            cerr << game.error << endl;
            abort();
        }
    };
    for (string name : {"adv", "bgm", "script", "se", "sec", "std", "system", "voice"}) {
        name += ".dat";
        check(game.mount(name, string(argv[1]) + "/" + name));
    }
    check(game.tables());
    cout << "Den SDK files=" << game.files.size() << " music=" << game.music.size()
         << " effects=" << game.sounds.size() << " offsets=" << game.offsets.size() << endl;

    SoundMixer<19> sound;
    auto &lib = sound.lib;
    lib.open = stb_vorbis_open_memory;
    lib.close = stb_vorbis_close;
    lib.samples = stb_vorbis_get_samples_float_interleaved;
    lib.info = stb_vorbis_get_info;
    lib.rewind = stb_vorbis_seek_start;
    sound.playing = true;
    unsigned ogg = 0, wav = 0, pcm8 = 0, loops = 0;
    uint64_t frames = 0;
    for (auto &[k, e] : game.files) {
        if (!k.ends_with(".ogg") && !k.ends_with(".wav"))
            continue;
        assert(game.audio(k));
        Track t(lib);
        assert(game.openTrack(t, k, 1));
        if (t.ogg) {
            ++ogg;
            uint64_t before = frames;
            while (t.refill()) {
                for (unsigned i = 0; i < t.frames * t.channels; ++i)
                    assert(isfinite(t.pcm[i]));
                frames += t.frames;
                t.cursor = t.frames;
                assert(frames - before < 3600ull * 192000);
            }
            assert(before != frames);
        } else {
            Wave w;
            assert(w.parse(e.read()));
            ++wav;
            pcm8 += w.bits == 8;
            assert(t.refill() && t.frames == w.bytes / (w.channels * (w.bits / 8)));
            frames += t.frames;
        }
    }
    for (auto &[id, m] : game.music) {
        if (!game.files.contains(m.key) || !m.key.ends_with(".ogg"))
            continue;
        auto t = make_unique<Track>(lib);
        assert(game.openTrack(*t, m.key, -1));
        t->loopStart = u32(u64(t->rate) * m.repeat / 1000);
        assert(t->skipFrames(u32(u64(t->rate) * m.start / 1000)));
        assert(t->refill());
        sound.tracks[0] = std::move(t);
        float output[4096] = {};
        sound.mix(output, 2048);
        for (auto v : output)
            assert(isfinite(v) && abs(v) <= 1);
        ++loops;
    }
    assert(ogg == 678 && wav == 161 && pcm8 == 1 && loops >= 18);
    cout << "PASS Den Vorbis=" << ogg << " PCM=" << wav << " 8-bit=" << pcm8
         << " full frames=" << frames << " music cues=" << loops << endl;
}
