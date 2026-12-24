// Structural and pixel-count checks for the original, unmodified data banks.
// Only emits counters. There are no screenshots and no decoded files.
#include "formats.hpp"
#include "../plugins/xuse/src/pictures.hpp"
#include <filesystem>
#include <cassert>
#include <iostream>
namespace fs = std::filesystem;
int main(int argc, char **argv) {
    using namespace xuse;
    assert(argc >= 2);
    u64 total = 0;
    u32 compressed = 0, raw = 0, paired = 0, wipes = 0, invalid = 0;
    for (int i = 1; i < argc; ++i) {
        Pictures p;
        unsigned n = 0;
        for (auto &item : fs::recursive_directory_iterator(argv[i])) {
            if (!item.is_regular_file())
                continue;
            auto file = item.path().string(), name = lower(item.path().filename().string());
            bool bmp = name.starts_with("mask") && name.ends_with(".bmp");
            bool plate = name.ends_with(".003") || name == "mask0000" || name.ends_with("_m0000") ||
                         name.ends_with("_a0000") || name == "m1-0000";
            if (!bmp && !plate)
                continue;
            ++n;
            auto size = fileSize(file);
            bool loaded = bmp ? p.bind("mask", unsigned(stoul(name.substr(4))),
                                       {{file, 0, u32(size)}, 0, 0, Plane::Palette})
                              : p.mount(name, file);
            if (!loaded) {
                cerr << "index error: " << name << endl;
                ++invalid;
            }
        }
        assert(n && p.match());
        for (auto &[id, plane] : p.color) {
            Image image;
            if (!p.image(id, image)) {
                cerr << "image decoding failed: " << id << endl;
                ++invalid;
                continue;
            }
            assert(plane.fits(image.w, image.h) && image.rgba.size() == image.w * image.h);
            total += image.rgba.size();
            if (plane.format == Plane::Bgr)
                ++raw;
            else
                ++compressed;
            if (id.starts_with("mask#")) {
                ++wipes;
                assert(all_of(image.rgba.begin(), image.rgba.end(),
                              [](u32 q) { return (q & 0xff) * 0x10101u == (q & 0xffffffu); }));
            }
            if (p.opacity.contains(id)) {
                ++paired;
                for (u32 q : image.rgba) {
                    auto a = q >> 24;
                    assert((q & 255) <= a && ((q >> 8) & 255) <= a && ((q >> 16) & 255) <= a);
                }
            }
        }
        for (auto &[id, a] : p.opacity) {
            Image mask;
            if (!a.image(mask)) {
                cerr << "alpha error: " << id << endl;
                ++invalid;
                continue;
            }
            if (a.format == Plane::Gray)
                ++raw;
            else
                ++compressed;
            total += mask.rgba.size();
        }
        cout << "banks=" << n << " colors=" << p.color.size() << " alpha=" << p.opacity.size()
             << endl;
    }
    cout << "raw=" << raw << " rle8=" << compressed << " alpha_pairs=" << paired
         << " transitions=" << wipes << " pixels=" << total << " invalid=" << invalid << endl;
    assert(raw && compressed && wipes && paired && !invalid);
}