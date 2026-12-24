// Exercise the same GLES path used by the Android plugin with authored pixels.
#define OCHA_TEST_PBUFFER
#include "engine.hpp"
#include "display.hpp"
#include <cassert>
#include <iostream>

using namespace ocha::majiro;
using Color = array<u8, 4>;
static void check(Display &stage, Color want, int x = 8, int y = 8) {
    Color pixel{};
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel.data());
    assert(glGetError() == GL_NO_ERROR && !stage.incomplete);
    for (int i = 0; i < 4; ++i)
        if (abs(int(want[i]) - int(pixel[i])) > 2) {
            cerr << "pixel " << x << "," << y << " channel " << i << " " << int(pixel[i])
                 << " expected " << int(want[i]) << endl;
            abort();
        }
}

int main(int argc, char **argv) {
    assert(argc == 1 || argc == 3);
    ocha::Engine engine("");
    OchaHost h{};
    h.abi = OCHA_ABI;
    h.size = sizeof h;
    h.context = &engine;
    h.lib_open = [](void *p, const char *lib) {
        return static_cast<ocha::Engine *>(p)->openLib(lib);
    };
    h.lib_sym = [](void *p, void *handle, const char *s) {
        return static_cast<ocha::Engine *>(p)->libSymbol(handle, s);
    };
    h.lib_close = [](void *p, void *handle) { static_cast<ocha::Engine *>(p)->closeLib(handle); };
    Display stage;
    assert(stage.attachWindow(&stage, 32, 32) && stage.beginFrame());
    Archive arc;
    Player p;
    p.arc = &arc;
    auto &pages = p.sprites.pages;
    auto &scene = p.scene;
    p.width = p.height = 32;
    auto run = [&](u32 id, vector<Value> a) {
        Value out;
        bool accepted = pages.run(id, a, arc, scene, 32, 32, out, p.failed);
        assert(accepted && !p.failed);
        return out.i;
    };
    auto sheet = [&](int mode = 1) { return run(0x83d81f59, {32, 32, mode}); };
    auto fill = [&](int id, int color, int w = 32) { run(0xd01be374, {id, 0, 0, w, 32, color}); };
    auto paint = [&](int id, int mode = 0) {
        auto source = pages.get(id);
        assert(source);
        Blit op{{source, {0, 0, 32, 32}}, {0, 0, 32, 32}};
        op.blend = mode;
        stage.paint(arc, p, op, 40, 22.5f, 0);
    };
    auto bg = [&](u32 rgba) { stage.drawColorRect(0, 0, 1280, 720, rgba); };
    auto red = sheet(), gray = sheet(0);
    fill(red, 0x0000ff);
    fill(gray, 0);
    run(0xf9705332, {red, gray});
    assert(run(0x70612db5, {red}) == gray);
    auto before = pages.get(red);
    fill(gray, 255, 16);
    bg(0xff0000ff);
    paint(red);
    check(stage, {0, 0, 255, 255});
    check(stage, {255, 0, 0, 255}, 24);
    auto previous = stage.raster(arc, p, {before, {0, 0, 32, 32}}, 0);
    stage.drawQuad(previous.id, 0, 0, 1280, 720, 0xffffffff, false, 0, previous.flip);
    check(stage, {255, 0, 0, 255});
    auto table = make_shared<array<u8, 256>>();
    (*table)[255] = 64;
    (*table)[0] = 192;
    int mapped = sheet(0);
    Blit lookup{{pages.get(gray), {0, 0, 32, 32}}, {0, 0, 32, 32}};
    lookup.lookup = table;
    lookup.replace = true;
    assert(pages.write(scene, mapped, lookup));
    paint(mapped);
    check(stage, {64, 64, 64, 255});
    check(stage, {192, 192, 192, 255}, 24);
    auto channel = run(0xf94b3586, {32, 32});
    fill(channel, 0xffffff);
    auto alpha = run(0x70612db5, {channel});
    fill(alpha, 191);
    paint(alpha);
    check(stage, {191, 191, 191, 255});
    auto ink = sheet();
    fill(ink, 0x204080);
    bg(0xff806040);
    paint(ink, 1);
    check(stage, {255, 160, 96, 255});
    bg(0xff806040);
    paint(ink, 3);
    check(stage, {64, 24, 8, 255});
    bg(0xff608040);
    paint(ink, 4);
    check(stage, {128, 128, 64, 255});
    int tint = sheet();
    fill(tint, 0x204080);
    run(0xfd128a61, {tint, 0, 0, 99999, 99999, 0, 0xffffff, 0});
    paint(tint);
    check(stage, {68, 68, 68, 255});
    run(0x61bae53c, {tint, 0, 0, 99999, 99999, 0x808080});
    paint(tint);
    check(stage, {34, 34, 34, 255});
    auto src = sheet(), dest = sheet();
    fill(src, 0x00ff00);
    fill(src, 0xff0000, 16);
    u32 seed = 447, expected = seed;
    for (unsigned i = 0; i < 24; ++i)
        expected = expected * 214013u + 2531011u;
    assert(pages.mosaic(scene, src, dest, {0, 0, 32, 32}, 0, 0, 16, seed) && seed == expected);
    paint(dest);
    check(stage, {0, 0, 255, 255});
    check(stage, {0, 255, 0, 255}, 24);
    for (int i = 0; i < 4096; ++i)
        fill(ink, i, (i & 15) + 1);
    assert(pages.get(ink)->blits.size() <= 2);
    if (argc == 3) {
        h.plugin_dir = argv[1];
        stage.glyphs.env = &h;
        assert(arc.scan(argv[2]) && arc.fontSize && stage.glyphs.load(arc));
        auto label = sheet();
        fill(label, 0);
        auto stamp = [&](u32 id, vector<Value> args) {
            assert(p.lettering.run(id, args, pages, scene, p.failed) && !p.failed);
        };
        stamp(0xe186d19a, {string(""), 18, 9});
        stamp(0x57f6310d, {label, 1, 1});
        stamp(0x90816c6e, {0x0000ff});
        stamp(0x35a89417, {string("A\xe4\xb8\xad")});
        assert(p.lettering.pen.x == 28);
        auto pixels = [&]() {
            array<Color, 32 * 32> result{};
            glReadPixels(0, 0, 32, 32, GL_RGBA, GL_UNSIGNED_BYTE, result.data());
            assert(glGetError() == GL_NO_ERROR && !stage.incomplete);
            return result;
        };
        paint(label);
        auto result = pixels();
        int narrow = 0, wide = 0;
        for (int i = 0; i < 32 * 32; i++) {
            assert(!result[i][1] && !result[i][2]);
            if (result[i][0] > 24)
                ++((i % 32 < 10) ? narrow : wide);
        }
        assert(narrow > 10 && wide > 20);
        int copy = sheet();
        Blit saved{{pages.get(label), {0, 0, 32, 32}}, {0, 0, 32, 32}};
        assert(pages.write(scene, copy, saved));
        fill(label, 0x00ff00);
        paint(label);
        check(stage, {0, 255, 0, 255});
        paint(copy);
        assert(pixels() == result);
        cout << "PASS Majiro fontout narrow/wide pixels " << narrow << "/" << wide
             << " and page copy" << endl;
    }
    stage.endFrame();
    stage.clear();
    cout << "PASS Majiro GLES mask, alpha lookup, snapshots, additive, multiply, maximum, tone and "
            "mosaic"
         << endl;
}
