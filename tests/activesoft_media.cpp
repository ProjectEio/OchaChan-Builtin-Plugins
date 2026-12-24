// Run on the ActiveSoft media0 fixture from the native matrix.
#include "formats.hpp"
#include "../plugins/activesoft/src/machine.hpp"
#include <cassert>
#include <iostream>

int main(int argc, char **argv) {
    using namespace activesoft;
    assert(argc == 2);
    Program p;
    for (string name : {"START.HGO", "SKY.EDT", "face.ed8", "song.wav", "one.wav", "bell.wav"}) {
        auto file = string(argv[1]) + "/" + name;
        auto size = fileSize(file);
        assert(size > 0 && size < 65536);
        p.put(lower(name), {file, 0, u32(size)});
    }
    assert(p.parse(p.read("start.hgo")) && Player::validate(p));
    Player vm;
    assert(vm.restore(p, {}, Bookmark{1}));
    Image bg, face;
    auto &scene = vm.scene;
    assert(scene.background == "sky.edt" && scene.face == "face.ed8");
    assert(loadImage(p, scene.background, bg) && bg.w == 4 && bg.h == 1);
    assert(bg.rgba == vector<u32>(4, 0xff070b13));
    assert(loadImage(p, scene.face, face) && face.w == 2 && face.h == 1);
    assert(face.rgba == vector<u32>(2, 0xff162030));
    assert(scene.voice == "one" && scene.music == "song" && scene.effect.empty());
    assert(vm.step() && scene.face.empty() && scene.music.empty() && scene.voice.empty());
    assert(scene.effect == "bell" && scene.background == "sky.edt");
    assert(!vm.step() && vm.ended);
    std::cout << "PASS HGO scene, EDT prediction/run, ED8 palette, music, voice and effect\n";
}
