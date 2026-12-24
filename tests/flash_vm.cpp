#include "movie.hpp"
#include "flash_game.hpp"
#include <cassert>
#include <fstream>
#include <iostream>

int main(int argc, char **argv) {
    assert(argc == 2);
    std::ifstream stream(argv[1], std::ios::binary);
    std::vector<unsigned char> file(std::istreambuf_iterator<char>(stream), {});
    flash::Movie swf;
    assert(swf.load(file));
    assert(!swf.playing && swf.frame == 0);
    assert(swf.fire(-1, 13) && swf.frame == 1 && !swf.playing);
    std::cout << "PASS upstream AVM1 button key event, frame jump and stop\n";
    for (size_t length = 0; length < file.size(); ++length) {
        flash::Movie truncated;
        assert(!truncated.load({file.begin(), file.begin() + length}));
    }
    auto raw = flashGame();
    flash::Movie game;
    assert(game.load({raw.begin(), raw.end()}));
    std::vector<unsigned> pixels(game.width * game.height);
    assert(game.render(pixels.data()) && pixels[0] == 0xff0000ff);
    int button = game.hit(game.width / 2, game.height / 2);
    assert(button >= 0 && game.hit(game.width + 1, 0) < 0);
    assert(game.fire(button, 8) && game.render(pixels.data()));
    assert(pixels[0] == 0xffff0000 && game.frame == 1 && game.hit(0, 0) < 0);
    std::cout << "PASS vector raster, hit area, release, removal and truncated SWF rejection\n";
}
