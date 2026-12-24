#include "../plugins/webgal/src/script.hpp"
#include "../plugins/kirikiri/src/script.hpp"
#include "../plugins/renpy/src/script.hpp"
#include "../plugins/unity/include/anim.hpp"
#include <cassert>
#include <iostream>
#include "story_routes.hpp"

constexpr ModuleSpec spec{"motion", "Motion test", {ocha_create_detector("entry.txt", "script", ocha_source())}};

int main() {
    using namespace ocha::playback;
    using ocha::unity::parseParam;
    assert(parseParam("x=2, Y=-3.5 time=1e-1", "y") == -3.5f);
    assert(parseParam("xx=2, x=6junk", "x", 5) == 5);
    assert(parseParam("time=nan", "time", 1) == 1);
    assert(parseParam("a=0, time=1e-1 ", "time") == .1f);
    storyRoutes();
    cout << "Story expressions, multi-file calls, conditional routes and restores passed" << endl;
    WebGAL player;
    player.execute("changeFigure:actor.bmp -id=actor;");
    assert(player.scene.sprites.size() == 1);
    auto before = player.scene.sprites.begin()->second;
    player.execute("setAnimation:enter-from-left -target=actor -duration=800;");
    assert(player.scene.motionMs == 800 && player.scene.entrances.size() == 1);
    auto entering = player.scene.entrances.begin()->second;
    assert(entering.offsetX == -1280 && Stage::tween(entering, before, .5f).offsetX == -640);
    player.execute("setAnimation:fade-in -target=actor;");
    assert(player.scene.entrances.begin()->second.alpha == 0);
    player.execute(
        R"(setTransform:{"position":{"x": -500,"y":25},"scale":{"x":1.5,"y":2},"alpha":0.5,"brightness":0.6,"saturation":0,"contrast":1.2} -target=actor -duration=600 -ease=linear;)");
    const auto &after = player.scene.sprites.begin()->second;
    assert(player.scene.duration() == 600 && player.scene.linear);
    auto mid = Stage::tween(before, after, .5f);
    assert(mid.offsetX == -250 && mid.offsetY == 12.5f && mid.scaleX == 1.25f &&
           mid.scaleY == 1.5f);
    assert(mid.alpha == .75f && mid.saturation == .5f && mid.brightness == .8f &&
           mid.contrast == 1.1f);
    player.execute(R"(setTransform:{"position":{"alpha":0,"x":3},"scale":{"y":20}} -target=actor;)");
    assert(after.alpha == .5f && after.offsetX == 3 && after.offsetY == 25);
    assert(after.scaleX == 1.5f && after.scaleY == 10);
    player.execute(R"(setTransform:{"alpha":1,"scale":} -target=actor;)");
    assert(after.alpha == .5f);
    KiriKiri kag;
    kag.execute("[image layer=1 storage=actor.bmp left=20 top=10]");
    kag.execute(R"tag([move layer=1 path="(80,50,128)" time=600])tag");
    const auto &moved = kag.scene.sprites.at(1);
    assert(moved.x == 80 && moved.y == 50 && moved.alpha == 128.f / 255.f);
    kag.execute("[quake time=800 hmax=6 vmax=3]");
    assert(kag.scene.duration() == 800 && kag.scene.shakeX == 6 && kag.scene.shakeY == 3);
    RenPy renpy;
    renpy.indexLine("image hero = im.FactorScale(\"actor.bmp\", 0.5)", 0);
    renpy.execute("show hero at left");
    assert(renpy.scene.sprites.begin()->second.scale == .5f);
    renpy.execute("linear 0.5 xpos 420 zoom 1.25 rotate 60 alpha 0.5");
    const auto &sprite = renpy.scene.sprites.begin()->second;
    assert(renpy.scene.motionMs == 500 && sprite.x == 420 && sprite.rotation == 60);
    assert(sprite.scale == 1.25f && sprite.alpha == .5f);
    cout << "Motion keyframes, opacity, color, rotation and shake passed" << endl;
}
