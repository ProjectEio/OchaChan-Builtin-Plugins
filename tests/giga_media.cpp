// Consume the two data packs written by giga_host.cpp.
#include "formats.hpp"
#include "../plugins/giga/src/install.hpp"
#include "../plugins/giga/src/mixer.hpp"
#include <cassert>
#include <iostream>
int main(int argc, char **argv) {
    using namespace giga;
    assert(argc == 2);
    string dir = argv[1];
    Script script;
    Installation install{script, dir};
    assert(install.pack(dir + "/data.gxp") && install.pack(dir + "/bincode.gxp"));
    assert(script.parse(install.script.read()) && Player::validate(script));
    assert(script.pictures.size() == 3 && script.durations.size() == 3);
    Player p;
    assert(p.restore(script, {}, Bookmark{1}));
    assert(p.stack.size() == 1 && p.data.at("score") == 14 && p.scene.music == "intro" &&
           p.scene.voice == "hello" && p.faces.at("A").size() == 2);
    assert(p.scene.background == "朝.bmp");
    Image picture;
    for (auto &[key, w, h, pixel] :
         vector<tuple<string, u32, u32, u32>>{{"朝.bmp", 640, 360, 0xff7b5310},
                                              {"coat.bmp", 196, 294, 0xff2b60fc},
                                              {"eyes.bmp", 160, 80, 0xff20b674}}) {
        assert(loadImage(script, key, picture));
        assert(picture.w == w && picture.h == h && picture.rgba.at(w * h / 2) == pixel);
    }
    for (auto &[key, ms] : script.durations) {
        Track track(script.decoder);
        assert(ms == 4 && track.open(script, key, false) && track.refill());
        assert(track.channels == 1 && track.rate == 8000 && track.frames == 32);
    }
    auto first = p.mark;
    auto before = p.scene;
    assert(p.step() && p.scene.voice.empty() && p.text.find("Lights") != string::npos);
    assert(p.step() && p.timer == 500 && p.flashIn == 100 && p.flashOut == 100 &&
           p.scene.shakeMs == 250 && p.scene.motionMs == 500 && p.effects[1] == "bell");
    for (auto slot : {0, 1}) {
        assert(Stage::sample(p.scene, before, slot, 0).x == 490);
        assert(Stage::sample(p.scene, before, slot, 250).x == 640);
        assert(Stage::sample(p.scene, before, slot, 500).x == 790);
    }
    assert(p.step() && p.choices.size() == 2 && p.data.at("score") == 15 && p.stack.empty());
    assert(p.scene.music.empty() && p.audioFade[0] == 80 && p.scene.sprites.empty());
    assert(p.step(1) && p.text == "Sea");
    auto right = p.mark;
    Player copy;
    assert(copy.restore(script, {}, right) && copy.text == "Sea");
    Player opening;
    assert(opening.restore(script, {}, first) && opening.scene.sprites.size() == 2);
    assert(opening.scene.voice == "hello" && opening.scene.music == "intro");
    right.answers[0] = 2;
    Player bad;
    assert(!bad.restore(script, {}, right));
    Mixer mixer;
    assert(!mixer.audible());
    mixer.playing = true;
    assert(mixer.audible());
    fill(begin(mixer.volume), end(mixer.volume), 0.f);
    assert(!mixer.audible());
    mixer.volume[2] = .2f;
    assert(mixer.audible());
    mixer.pause(true);
    assert(!mixer.audible());
    mixer.pause(false);
    mixer.set(script, 0, "intro", 20);
    array<float, 1920> samples{};
    assert(mixer.tracks[0] && mixer.tracks[0]->gain() == 0);
    assert(mixer.tracks[0]->mix(samples.data(), 480, 1));
    assert(mixer.tracks[0]->gain() == .5f);
    mixer.set(script, 0, {}, 10);
    assert(!mixer.tracks[0] && mixer.tracks[6] && mixer.tracks[6]->gain() == .5f);
    assert(!mixer.tracks[6]->mix(samples.data(), 480, 1));
    cout << "PASS GXP resource pixels, layered interpolation, PCM, gain envelope, subroutine and "
            "menu saves"
         << endl;
}
