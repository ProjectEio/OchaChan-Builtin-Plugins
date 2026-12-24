// Test original PackOnly archives and their accompanying MPEG opener.
// A script directory without executable DSF input must remain unplayable.
#include "formats.hpp"
#include "../plugins/flyingshine/src/media.hpp"
#include "../plugins/flyingshine/src/machine.hpp"
#include "stb_vorbis.c"
#include <cassert>
#include <cmath>
#include <iostream>

using namespace flyingshine;
int main(int argc, char **argv) {
    assert(argc == 3);
    string root = string(argv[1]) + "/";
    Library data;
    for (auto name : {"bgm.pd", "cg.pd", "se.pd", "voice.pd"}) {
        bool ok = data.archive(root + name);
        if (!ok)
            cerr << data.error << endl;
        assert(ok);
    }
    Vorbis codec;
    codec.open = stb_vorbis_open_memory;
    codec.close = stb_vorbis_close;
    codec.samples = stb_vorbis_get_samples_float_interleaved;
    codec.rewind = stb_vorbis_seek_start;
    codec.info = stb_vorbis_get_info;
    unsigned images = 0, sounds = 0, alpha = 0;
    uint64_t pixels = 0, samples = 0;
    u32 hashes = 0;
    for (auto &[key, entry] : data.files) {
        if (key.ends_with(".png")) {
            Image im;
            assert(loadImage(data, key, im));
            ++images;
            pixels += im.rgba.size();
            hashes ^= ocha::runtime::fnv1a(reinterpret_cast<const u8 *>(im.rgba.data()),
                                           u32(im.rgba.size() * 4));
            alpha += any_of(im.rgba.begin(), im.rgba.end(), [](u32 c) { return c >> 24 != 255; });
        } else {
            assert(key.ends_with(".ogg"));
            Track track(codec);
            assert(track.open(data, key.substr(0, key.size() - 4), false));
            unsigned frames = 0;
            while (track.refill()) {
                assert(track.frames > 0);
                for (u32 i = 0; i < track.channels * track.frames; ++i)
                    assert(isfinite(track.pcm[i]));
                frames += track.frames;
                track.cursor = track.frames;
            }
            assert(frames > 0);
            samples += frames;
            ++sounds;
        }
    }
    cout << "PackOnly images=" << images << " pixels=" << pixels << " alpha=" << alpha
         << " combined=" << hashes << " sounds=" << sounds << " samples=" << samples << endl;
    assert(images == 545 && pixels == 96411800 && sounds == 1959 && samples == 306048304 &&
           alpha == 426 && hashes == 3155826559u);
    auto path = root + "FS_LOGO.avi";
    Entry source{path, 0, u32(fileSize(path))};
    Film f;
    assert(f.load(source) && f.measure());
    assert(f.sound);
    Track audio(codec);
    assert(f.soundtrack(audio));
    cout << "MPEG frames=" << f.info.frames << " fps=" << f.info.fps << " MP2=" << audio.wavSize / 4
         << endl;
    assert(f.info.frames == 180 && f.frame.w == 320 && f.frame.h == 240);
    assert(audio.rate == 44100 && audio.wavSize / 4 == 230 * 1152);
    set<u32> seen;
    vector<u32> signatures;
    auto hash = [&]() {
        return ocha::runtime::fnv1a(reinterpret_cast<const u8 *>(f.frame.rgba.data()),
                                    u32(f.frame.rgba.size() * 4));
    };
    for (unsigned i = 0; i < f.info.frames; ++i) {
        assert(f.read(i));
        auto h = hash();
        signatures.push_back(h);
        seen.insert(h);
    }
    assert(seen.size() >= 20);
    for (unsigned i : {0, 36, 72, 179, 10})
        assert(f.read(i) && hash() == signatures[i]);

    // Exercise the source's START -> movie -> TITLE sequence only. Keep
    // the trial script archive separate from the public text subprograms.
    string scripts = string(argv[2]) + "/";
    for (auto key : {"start.dsf", "maketwin.dsf"}) {
        auto path = scripts + key;
        assert(data.add(key, path, 0, fileSize(path)));
    }
    assert(data.add("fs_logo.avi", path, 0, fileSize(path)));
    assert(data.linkFile("start") && data.compile("start.dsf") && data.compile("maketwin.dsf"));
    assert(data.resolve() && data.connect() && data.media(codec));
    Player vm;
    vm.begin(data, true);
    assert(vm.step() && vm.scene.sprites.size() == 1 && vm.timer == 250 && vm.movie.empty());
    Image bg;
    assert(loadImage(data, vm.scene.sprites.at(0).file, bg) && bg.w == 640 && bg.h == 480);
    assert(vm.step() && !vm.movie.empty());
    auto &opening = data.movies.at(vm.movie);
    assert(opening.frames == 180 && opening.fps == 30);
    assert(vm.step() && vm.scene.sprites.empty() && vm.movie.empty() && vm.timer == 250);
    assert(!vm.step() && vm.ended && vm.title);
    assert(data.story == 0 && !data.find("adstart.dsf"));
    cout << "PASS DSF START through movie and title dispatch only" << endl;
    assert(!data.archive(root + "script.pd") && data.files.size() == 2507 &&
           data.error.find("PackPlus") != string::npos);
    cout << "PASS Flying Shine decoded original media, distinct frames=" << seen.size() << endl;
}
