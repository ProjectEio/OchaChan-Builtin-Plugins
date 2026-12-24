// Test the unmodified data-only subset of the publisher trial. The program
// itself is not loaded. No game media is saved by this test.
#include "formats.hpp"
#include "../plugins/lambda/src/player.hpp"
#include "runtime/sound.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
using namespace lambda_cls;
namespace fs = std::filesystem;

int main(int argc, char **argv) {
    assert(argc == 2);
    fs::path dir(argv[1]);
    vector<string> order;
    assert(Archive::manifest((dir / "BOOT.DAT").string(), order) && order.size() == 5);
    Program p;
    map<string, fs::path> paths;
    for (auto &e : fs::recursive_directory_iterator(dir)) {
        if (!e.is_regular_file())
            continue;
        auto path = e.path();
        string name = lower(fs::relative(path, dir).generic_string());
        assert(paths.emplace(name, path).second);
        if (name.ends_with(".ogg") || name.ends_with(".wav"))
            p.addAudioPath(name, path.string());
    }
    for (auto &name : order) {
        assert(paths.contains(name));
        p.hash(name);
        assert(p.mount(paths.at(name).string()));
    }
    assert(p.recordCount == 2944 && p.members.size() == 2942 && p.variants.size() == 1);
    unsigned textures = 0, framesCount = 0, raw = 0, ogg = 0, external = 0, ignored = 0;
    uint64_t total = 0, pixels = 0;
    Vorbis lib;
    lib.open = stb_vorbis_open_memory;
    lib.close = stb_vorbis_close;
    lib.samples = stb_vorbis_get_samples_float_interleaved;
    lib.info = stb_vorbis_get_info;
    lib.rewind = stb_vorbis_seek_start;
    for (auto &[key, items] : p.variants) {
        assert(items.size() == 2 && !p.members.contains(key));
        for (auto &entry : items) {
            ++textures;
            auto bytes = entry.read();
            vector<Frame> info;
            assert(frames(bytes, info));
            for (auto &f : info) {
                Image image;
                assert(decode(bytes, f, image));
                pixels += uint64_t(image.w) * image.h;
                ++framesCount;
            }
        }
    }
    for (auto &[key, entry] : p.members) {
        auto bytes = entry.read(64u << 20);
        assert(bytes.size() > 12);
        string_view sig(reinterpret_cast<const char *>(bytes.data()), 12);
        if (sig.starts_with("CLS_TEXFILE")) {
            if (!p.bind(key, true)) {
                cerr << "invalid texture " << textures << " bytes " << bytes.size() << endl;
                return 3;
            }
            ++textures;
            for (auto &f : p.pictures.at(key)) {
                pixels += uint64_t(f.width) * f.height;
                ++framesCount;
            }
        } else if (sig.starts_with("RIFF") || sig.starts_with("OggS") || sig == "CLS_FILENAME") {
            if (!p.bind(key, false)) {
                cerr << "invalid sound " << raw << '/' << ogg << '/' << external << endl;
                return 4;
            }
            Track t(lib);
            assert(t.open(p, key, false));
            if (sig == "CLS_FILENAME")
                ++external;
            else if (t.ogg)
                ++ogg;
            else
                ++raw;
            unsigned decoded = 0;
            if (t.ogg) {
                while (t.refill()) {
                    for (unsigned j = 0; j < t.frames * t.channels; ++j)
                        assert(isfinite(t.pcm[j]));
                    decoded += t.frames;
                    t.cursor = t.frames;
                }
            } else {
                assert(t.refill());
                decoded = t.frames;
                float buffer[256]{};
                assert(t.mix(buffer, 128, .5f));
            }
            assert(decoded > 0);
            total += decoded;
        } else
            ++ignored;
    }
    cout << "Lambda trial textures=" << textures << " frames=" << framesCount
         << " pixels=" << pixels << endl;
    cout << "Lambda Ogg=" << ogg << " PCM=" << raw << " external=" << external
         << " samples=" << total << endl;
    assert(ignored == 1 && textures == 360 && framesCount == 473);
    assert(ogg == 2513 && raw == 64 && external == 6);
    assert(total == 239445131 && pixels == 80797908);
    assert(!p.compile() && p.error.find("唯一的开场") != string::npos);
    cout << "PASS native asset loading and explicit rejection without scenario entry" << endl;
}
