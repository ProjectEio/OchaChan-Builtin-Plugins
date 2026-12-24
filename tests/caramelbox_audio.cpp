#include "../plugins/caramelbox/src/program.hpp"
#include <cassert>
#include <iostream>
int main(int argc, char **argv) {
    using namespace caramel;
    assert(argc == 2);
    Program g;
    assert(g.mount(argv[1]));
    Sound sound;
    auto &lib = sound.lib;
    lib.open = stb_vorbis_open_memory;
    lib.close = stb_vorbis_close;
    lib.samples = stb_vorbis_get_samples_float_interleaved;
    lib.info = stb_vorbis_get_info;
    lib.rewind = stb_vorbis_seek_start;
    sound.playing = true;
    unsigned ogg = 0, wav = 0;
    uint64_t frames = 0;
    for (auto &[key, entry] : g.files) {
        if (!key.ends_with(".ogg") && !key.ends_with(".wav"))
            continue;
        auto id = key.substr(0, key.size() - 4);
        assert(g.audio(id));
        Track t(lib);
        assert(t.open(g, id, false));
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
            assert(before < frames);
        } else {
            ++wav;
            assert(t.refill());
            frames += t.frames;
        }
        sound.play(g, 2, id);
        float stereo[4096] = {};
        sound.mix(stereo, 2048);
        for (auto v : stereo)
            assert(isfinite(v) && abs(v) <= 1);
    }
    assert(ogg == 2212 && wav == 14);
    cout << "PASS Caramel BOX Ogg=" << ogg << " PCM=" << wav
         << " stereo mix, decoded frames=" << frames << endl;
}
