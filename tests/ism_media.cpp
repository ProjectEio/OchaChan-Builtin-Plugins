// Static decode of original ISA members. This emits counts only.
#include "formats.hpp"
#include "../plugins/ism/src/program.hpp"
#include "stb_vorbis.c"
#include <cassert>
#include <iostream>
int main(int argc, char **argv) {
    using namespace ism;
    assert(argc > 1);
    Vorbis codec;
    codec.open = stb_vorbis_open_memory;
    codec.close = stb_vorbis_close;
    codec.samples = stb_vorbis_get_samples_float_interleaved;
    codec.info = stb_vorbis_get_info;
    codec.rewind = stb_vorbis_seek_start;
    size_t images = 0, audio = 0, alpha = 0, bad = 0;
    u64 pixels = 0, frames = 0;
    u32 aggregate = 0;
    for (int i = 1; i < argc; ++i) {
        ocha::pack::MountedPack pack;
        assert(ocha::pack::mountArchive<ocha::pack::mountIsmIsa>(argv[i], pack));
        Program p;
        p.decodeImage = Program::decode;
        for (auto &file : pack.entries) {
            string key = resourceName(utf8(file.name));
            assert(!p.files.contains(key));
            p.put(key, {argv[i], u32(file.offset), u32(file.size)});
        }
        for (auto &[key, member] : p.files) {
            if (key.ends_with(".png")) {
                Image im;
                if (!loadImage(p, key, im)) {
                    ++bad;
                    continue;
                }
                ++images;
                pixels += im.rgba.size();
                if (any_of(im.rgba.begin(), im.rgba.end(), [](u32 c) { return (c >> 24) < 255; }))
                    ++alpha;
                aggregate ^= ocha::runtime::fnv1a(reinterpret_cast<u8 *>(im.rgba.data()),
                                                  u32(im.rgba.size() * 4));
            } else if (key.ends_with(".ogg")) {
                Track track(codec);
                if (!track.open(p, key.substr(0, key.size() - 4), false) || !track.ogg) {
                    ++bad;
                    continue;
                }
                u64 count = 0;
                while (track.refill()) {
                    assert(track.frames > 0 && count < 500000000);
                    count += track.frames;
                }
                if (!count) {
                    ++bad;
                    continue;
                }
                ++audio;
                frames += count;
            }
        }
    }
    cout << "images=" << images << " alpha=" << alpha << " pixels=" << pixels
         << " digest=" << aggregate << " ogg=" << audio << " frames=" << frames
         << " invalid=" << bad << endl;
    assert(!bad && (images || audio));
}
