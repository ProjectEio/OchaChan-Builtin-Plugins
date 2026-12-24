// Run the production shader and compositor against an offscreen GLES surface.
#define OCHA_TEST_PBUFFER
#include "story_routes.hpp"
#include <cstdio>
constexpr ModuleSpec spec{"pixels", "Story test", {ocha_create_detector("entry.txt", "script", ocha_source())}};

int main() {
    using namespace ocha::playback;
    storyRoutes();
    Stage gpu;
    assert(gpu.beginFrame());
    printf("GPU %s / %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
    auto makeTexture = [&](string key, vector<u32> pixels) {
        auto id = gpu.uploadTexture(pixels.data(), u32(pixels.size()), 1);
        assert(id);
        gpu.textures[key] = {id, u32(pixels.size()), 1, 0};
    };
    makeTexture("sheet.bmp", {0xff0000ff, 0xff00ff00, 0xffff0000});
    makeTexture("red.bmp", {0xff0000ff});
    makeTexture("blue.bmp", {0xffff0000});
    auto pixel = [&](int x, int y, int r, int g, int b) {
        unsigned char p[4]{};
        glReadPixels(x, 719-y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
        if (abs(p[0]-r) > 2 || abs(p[1]-g) > 2 || abs(p[2]-b) > 2) {
            fprintf(stderr, "Unexpected RGB(%d,%d,%d) at %d,%d, expected %d,%d,%d\n",
                    p[0], p[1], p[2], x, y, r, g, b);
            abort();
        }
        assert(glGetError() == GL_NO_ERROR);
    };
    Resources arc;
    KiriKiri vm;
    vm.execute("[image layer=base storage=blue.bmp]");
    vm.execute("[image layer=1 storage=red.bmp left=50 top=50 width=100 height=100 index=20]");
    vm.execute("[image layer=2 storage=blue.bmp left=100 top=50 width=100 height=100 index=10]");
    gpu.scene(arc, vm, {}, 1);
    pixel(75, 100, 255, 0, 0);
    pixel(125, 100, 255, 0, 0);
    pixel(175, 100, 0, 0, 255);
    vm.execute("[layopt layer=2 index=30 opacity=128]");
    gpu.scene(arc, vm, {}, 1);
    pixel(125, 100, 127, 0, 128);
    vm.execute("[layopt layer=2 visible=false]");
    vm.execute(R"ks([move layer=1 path="(150,50,255)(150,150,255)" time=200])ks");
    gpu.scene(arc, vm, {}, .25f);
    pixel(75, 100, 0, 0, 255);
    pixel(125, 60, 255, 0, 0);
    gpu.scene(arc, vm, {}, .75f);
    pixel(125, 100, 0, 0, 255);
    pixel(175, 170, 255, 0, 0);
    ONScripter ns;
    ns.execute(R"(lsp 7,":a/3,50,2;sheet.bmp",50,50)");
    ns.scene.sprites.at(7).width = ns.scene.sprites.at(7).height = 100;
    gpu.scene(arc, ns, {}, 1, 50);
    pixel(50, 50, 0, 255, 0);
    pixel(149, 149, 0, 255, 0);
    gpu.scene(arc, ns, {}, 1, 100);
    pixel(100, 100, 0, 0, 255);
    ns.execute("vsp 7,0");
    ns.scene.background = "red.bmp";
    ns.scene.fadeMs = 500;
    gpu.scene(arc, ns, vm.scene, .5f);
    pixel(350, 300, 128, 0, 127);
    gpu.scene(arc, ns, vm.scene, 1);
    pixel(350, 300, 255, 0, 0);
    gpu.endFrame();
    gpu.clear();
    puts("PASS story routes, saves, layer priority, visibility, alpha, motion, sprite cells and crossfade");
}
