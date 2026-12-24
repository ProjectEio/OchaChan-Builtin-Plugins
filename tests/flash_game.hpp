#pragma once
#include <string>

// An authored two-screen SWF. The red vector button advances on release,
// and the second screen stops on blue. No external scripts or game assets.
inline std::string flashGame() {
    using namespace std::string_literals;
    auto word = [](unsigned x) { return std::string{char(x), char(x >> 8)}; };
    struct Bits {
        std::string bytes;
        unsigned pos = 0;
        void add(unsigned value, unsigned width) {
            while (width--) {
                if (!(pos & 7))
                    bytes += '\0';
                bytes.back() |= char(((value >> width) & 1) << (7 - (pos & 7)));
                pos++;
            }
        }
    };
    Bits bounds;
    bounds.add(13, 5);
    for (auto v : {0, 4000, 0, 2000})
        bounds.add(v, 13);
    auto shape = [&](int id, std::string color) {
        Bits path;
        path.add(0x10, 8); // One fill bit, no stroke bits.
        path.add(4, 6);
        path.add(1, 1);
        for (int side = 0; side < 4; ++side) {
            path.add(3, 2);
            path.add(11, 4);
            path.add(0, 1);
            path.add(side & 1, 1);
            path.add((side & 1 ? 2000 : 4000) * (side < 2 ? 1 : -1), 13);
        }
        path.add(0, 6);
        return word(id) + bounds.bytes + "\1\0"s + color + "\0"s + path.bytes;
    };
    auto movie = bounds.bytes + word(24 * 256) + word(2);
    auto tag = [&](unsigned type, std::string data = {}) {
        movie += word(type * 64 + unsigned(data.size())) + data;
    };
    tag(2, shape(1, "\xff\0\0"s));
    tag(2, shape(2, "\0\0\xff"s));
    tag(7, word(3) + "\x0f"s + word(1) + word(1) + "\0\0\x81\2\0\1\0\0"s);
    tag(26, "\6"s + word(1) + word(3) + "\0"s);
    tag(12, "\7\0"s);
    tag(1);
    tag(28, word(1));
    tag(26, "\6"s + word(1) + word(2) + "\0"s);
    tag(12, "\7\0"s);
    tag(1);
    tag(0);
    return "FWS\6"s + word(unsigned(movie.size() + 8)) + word(0) + movie;
}
