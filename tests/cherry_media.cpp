// Run after the engine matrix. Verify that the packaged SCW fixture produces
// sprite and audio state, including when the player restores the second page.
#include "formats.hpp"
#include "../plugins/cherry/src/scenario.hpp"
#include <cassert>
#include <iostream>

int main(int argc, char **argv) {
    using namespace cherry;
    assert(argc == 2);
    Script script;
    for (string name : {"face.bmp", "voice.wav", "story.scw"}) {
        string path = string(argv[1]) + "/" + name;
        const auto n = fileSize(path);
        assert(n && n <= 65536);
        script.put(name, Entry{path, 0, u32(n)});
    }
    assert(script.parse(script.read("story.scw")));
    Player player;
    assert(player.restore(script, {}, Bookmark{1}));
    assert(player.text == "Day one" && player.scene.sprites.empty() && player.scene.voice.empty());
    assert(player.step());
    const auto saved = player.mark;
    auto check = [](const Player &p) {
        assert(p.text == "Harbour" && p.scene.voice == "voice");
        assert(p.scene.sprites.at(0).file == "face.bmp");
    };
    check(player);
    assert(player.step() && player.scene.voice.empty());
    Player resumed;
    assert(resumed.restore(script, {}, saved));
    check(resumed);
    Image image;
    assert(loadImage(script, resumed.scene.sprites.at(0).file, image));
    assert(image.w == 1 && image.h == 1);
    Vorbis decoder;
    Track track(decoder);
    assert(track.open(script, resumed.scene.voice, false) && track.channels == 1 &&
           track.rate == 8000 && track.refill());
    std::cout << "PASS GsWin restored portrait and voice, BMP pixels and PCM frames\n";
}
