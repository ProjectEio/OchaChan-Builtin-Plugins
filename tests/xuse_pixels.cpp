// Offscreen ES 3 regression. Two synthetic colors and a horizontal gradient
// test both directions, the endpoints, and rebuilding after losing the surface.
#include "formats.hpp"
#include "../plugins/xuse/src/display.hpp"
#include <cassert>
#include <iostream>
using namespace xuse;

int main() {
    Library g;
    g.decodeImage = Library::image;
    Bytes b;
    for (int x = 0; x < 256; ++x) {
        b.push_back(1);
        b.push_back(u8(x));
    }
    b.insert(b.end(), {0, 0, 0, 1});
    Entry memory{"", 0, u32(b.size())};
    memory.unpack = [b] { return b; };
    assert(g.pictures.bind("mask", 1, {memory, 256, 1, Plane::Runs}));
    Player p;
    p.game = &g;
    p.scene.clearColor = 0xffff0000;
    p.scene.fadeMs = 1000;
    p.wipe = Pictures::key("mask", 1);
    Scene old;
    old.clearColor = 0xff0000ff;
    Display screen;
    unsigned samples = 0;
    for (int pass = 0; pass < 2; ++pass) {
        assert(screen.attachWindow(&screen, 256, 32));
        for (bool reversed : {false, true}) {
            p.reverseWipe = reversed;
            screen.captured = false;
            int prior = -1;
            for (int j = 0; j <= 16; ++j) {
                assert(screen.beginFrame());
                screen.scene(g, p, old, float(j) / 16, 0, 0);
                assert(screen.failure.empty());
                u8 row[256 * 4];
                glReadPixels(0, 16, 256, 1, GL_RGBA, GL_UNSIGNED_BYTE, row);
                assert(glGetError() == GL_NO_ERROR);
                int sum = 0;
                for (int x = 0; x < 256; ++x) {
                    auto pixel = row + x * 4;
                    assert(pixel[1] < 2 && abs(pixel[0] + pixel[2] - 255) <= 2);
                    assert(j != 0 || pixel[2] == 255);
                    assert(j != 16 || pixel[0] == 255);
                    if (x > 0)
                        assert(reversed ? pixel[0] >= pixel[-4] : pixel[0] <= pixel[-4]);
                    sum += pixel[0];
                    ++samples;
                }
                assert(sum > prior);
                prior = sum;
                if (j == 8) {
                    assert(row[0] == (reversed ? 0 : 255));
                    assert(row[4 * 255] == (reversed ? 255 : 0));
                }
                screen.endFrame();
            }
        }
        screen.clear();
    }
    std::cout << "PASS two GLES surfaces, 68 frames, " << samples << " mask pixels" << std::endl;
}