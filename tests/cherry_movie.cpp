// Optional GsWin MPEG-1 elementary stream test. No frames are written.
#include "formats.hpp"
#include "../plugins/cherry/src/movie.hpp"
#include <cassert>
#include <iostream>
int main(int argc, char **argv) {
    using namespace cherry;
    assert(argc == 3);
    auto n = fileSize(argv[1]);
    assert(n && n < UINT32_MAX);
    Movie movie;
    assert(movie.open({argv[1], 0, u32(n)}));
    set<u32> samples;
    while (movie.next()) {
        auto &image = movie.image;
        u32 check = 0;
        for (size_t i = 0; i < image.rgba.size(); i += 619) {
            assert((image.rgba[i] >> 24) == 255);
            check = check * 16777619u ^ image.rgba[i];
        }
        samples.insert(check);
    }
    std::cout << "frames=" << movie.frames << " fps=" << movie.fps << " " << movie.image.w << "x"
              << movie.image.h << " distinct=" << samples.size() << " complete=" << movie.finished()
              << std::endl;
    assert(movie.finished() && movie.frames == u32(std::stoi(argv[2])) && samples.size() > 1);
}
