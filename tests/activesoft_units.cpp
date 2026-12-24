// Standalone, optional format check. Each argument is an HGO/resource folder
// or an unmodified A98FAST.PAK/A98SYS.PAK. Nothing is extracted or played.
#include "formats.hpp"
#include "../plugins/activesoft/src/unit.hpp"
#include "../plugins/activesoft/src/images.hpp"
#include "../plugins/activesoft/src/package.hpp"
#include "../plugins/activesoft/src/wave.hpp"
#include <iostream>
#include <filesystem>
#include <cassert>
namespace fs = std::filesystem;
using namespace activesoft;
struct Audit {
    Resources data;
    size_t scripts = 0, functions = 0, units = 0, cases = 0, menus = 0, pictures = 0, sounds = 0,
           errors = 0;
    uint64_t pixels = 0, frames = 0;
    void entry(string name, const Entry &e) {
        name = lower(name);
        data.files[name] = e;
        if (name.ends_with(".hgo")) {
            Unit unit;
            if (!unit.parse(e.read(16u << 20))) {
                ++errors;
                std::cerr << "invalid unit " << name << " at " << unit.invalidAt << " word "
                          << std::hex << (unit.code.empty() ? 0 : unit.code.back().op) << std::dec
                          << "\n";
                return;
            }
            ++scripts;
            functions += unit.functions.size();
            units += unit.code.size();
            cases += unit.switches.size();
            for (auto &item : unit.code)
                menus += item.op == 0x480 || item.op == 0x490;
        } else if (name.ends_with(".edt") || name.ends_with(".ed8") || name.ends_with(".sal")) {
            Image out;
            if (!decode(data, name, out) || out.rgba.size() != size_t(out.w) * out.h) {
                if (++errors < 10)
                    std::cerr << "invalid " << name << " " << out.w << "x" << out.h << "\n";
                return;
            }
            ++pictures;
            pixels += out.rgba.size();
        } else if (name.ends_with(".wav")) {
            bindWave(data.files.at(name));
            name.resize(name.size() - 4);
            Vorbis lib;
            Track track(lib);
            if (!track.open(data, name, false) || !track.wavSize || !track.refill()) {
                if (++errors < 10)
                    std::cerr << "invalid PCM " << name << "\n";
                return;
            }
            if (e.size != track.data.size()) {
                u32 check = ~u32{};
                for (u32 x = 0; x < track.wavSize; ++x) {
                    check ^= track.data[track.wav + x];
                    for (unsigned i = 0; i < 8; ++i)
                        check = (check >> 1) ^ ((check & 1) ? 0xedb88320u : 0);
                }
                std::cout << "MSADPCM " << track.wavSize / 2 << " " << std::hex << ~check
                          << std::dec << "\n";
            }
            ++sounds;
            frames += track.wavSize / (2 * track.channels);
        }
    }
    void scan(const string &source) {
        if (fs::is_directory(source)) {
            for (auto &it : fs::directory_iterator(source))
                if (it.is_regular_file())
                    entry(it.path().filename().string(),
                          {it.path().generic_string(), 0, u32(it.file_size())});
        } else {
            using namespace ocha::pack;
            MountedPack pack;
            assert(mountArchive<mountA98Sys>(source.c_str(), pack));
            for (auto &e : pack.entries)
                entry(e.name, {source, u32(e.offset), u32(e.size)});
        }
    }
};
int main(int argc, char **argv) {
    assert(argc > 1);
    Audit test;
    for (int i = 1; i < argc; ++i)
        test.scan(argv[i]);
    std::cout << (test.errors ? "FAIL" : "PASS") << " units=" << test.scripts
              << " functions=" << test.functions << " commands=" << test.units
              << " switches=" << test.cases << " menus=" << test.menus
              << " images=" << test.pictures << " pixels=" << test.pixels << " PCM=" << test.sounds
              << " frames=" << test.frames << " failures=" << test.errors << "\n";
    return test.errors || !test.scripts;
}
