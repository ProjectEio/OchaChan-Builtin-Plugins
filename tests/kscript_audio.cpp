// Exercise every stream in a local trial without exporting any media.
#include "../plugins/kscript/src/archive.hpp"
#include "../plugins/shared/runtime/sound.hpp"
#include <cassert>
#include <iostream>
int main(int argc, char **argv) {
    using namespace kscript;
    assert(argc == 2);
    Archive a;
    Sound mixer;
    auto &lib = mixer.lib;
    lib.open = stb_vorbis_open_memory;
    lib.close = stb_vorbis_close;
    lib.samples = stb_vorbis_get_samples_float_interleaved;
    lib.info = stb_vorbis_get_info;
    lib.rewind = stb_vorbis_seek_start;
    mixer.playing = true;
    unsigned count = 0;
    uint64_t frames = 0;
    for (auto name : {"bgm", "voice", "se"}) {
        assert(a.mount(string(argv[1]) + "/" + name + ".kpc"));
    }
    array<float, 4096> out;
    unsigned nonzero = 0;
    for (auto &[key, entry] : a.files) {
        assert(a.sound(key));
        auto base = key.substr(0, key.size() - 4);
        bool music = base.starts_with("bgm");
        Track track(lib);
        assert(track.open(a, base, false));
        float peak = 0;
        uint64_t before = frames;
        while (track.refill()) {
            for (unsigned j = 0; j < track.frames * track.channels; j++) {
                auto v = track.pcm[j];
                assert(isfinite(v));
                peak = max(peak, abs(v));
            }
            frames += track.frames;
            track.cursor = track.frames;
            assert(frames - before < 48000ull * 3600);
        }
        assert(frames != before);
        nonzero += peak > .0001f;
        mixer.play(a, music ? 0 : base.starts_with("se") ? 2 : 1, base);
        out.fill(0);
        mixer.mix(out.data(), 2048);
        for (auto v : out)
            assert(isfinite(v) && abs(v) <= 1);
        ++count;
    }
    assert(count == 590 && nonzero > 500);
    cout << "PASS KScript Vorbis streams=" << count << " nonzero=" << nonzero
         << " full frames=" << frames << " mixer=48000Hz stereo" << endl;
}
