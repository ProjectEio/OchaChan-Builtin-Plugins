// Link this optional test to the repository's stb_vorbis.c. The input is the
// untouched trial directory. It produces no audio, images or text artifacts.
#include "formats.hpp"
#include "../plugins/taskforce/src/compositor.hpp"
#include "../plugins/taskforce/src/mixer.hpp"
#include <cassert>
#include <iostream>
int main(int argc, char **argv) {
    using namespace taskforce;
    assert(argc == 2);
    Assets arc;
    string root = string(argv[1]) + "/";
    assert(arc.load(root + "taskforce.xml", root + "musume_trial.dat"));
    Mixer audio;
    audio.lib.open = stb_vorbis_open_memory;
    audio.lib.close = stb_vorbis_close;
    audio.lib.samples = stb_vorbis_get_samples_float_interleaved;
    audio.lib.info = stb_vorbis_get_info;
    audio.lib.rewind = stb_vorbis_seek_start;
    Player game;
    game.begin(arc);
    assert(game.advance() && game.stop == Stop::Delay && !game.audio[0].file.empty() &&
           game.audio[0].loopSample > 0 && !game.audio[1].file.empty());
    assert(audio.sync(game));
    array<float, 2048> audioFrame{};
    float peak = 0;
    for (int i = 0; i < 128; i++) {
        audioFrame.fill(0);
        audio.mix(audioFrame.data(), 1024);
        for (auto sample : audioFrame) {
            assert(isfinite(sample) && abs(sample) <= 1.f);
            peak = max(peak, abs(sample));
        }
    }
    assert(peak > .01f);
    auto &music = *audio.tracks[0];
    auto first = music.channel.loopSample;
    assert(music.seek(music.info.frames - 30));
    audioFrame.fill(0);
    assert(music.mix(audioFrame.data(), 256, 1, peak));
    assert(music.cursor >= first && music.cursor <= first + 1100);
    unsigned eight = 0, sixteen = 0;
    for (auto &[name, e] : arc.files) {
        if (!name.ends_with(".wav"))
            continue;
        Stream clip;
        Channel source{name, 1, false, 0, 0};
        assert(clip.open(arc, audio.lib, source));
        if (clip.info.bits == 8)
            ++eight;
        else if (clip.info.bits == 16)
            ++sixteen;
        else
            assert(false);
        assert(clip.info.frames > 0);
        audioFrame.fill(0);
        clip.mix(audioFrame.data(), 512, .8f, peak);
        for (auto sample : audioFrame)
            assert(isfinite(sample) && abs(sample) <= 1.f);
    }
    assert(eight + sixteen == 317);
    std::cout << "PASS Taskforce mixed voice, BGM, exact loop-in point and " << eight << " PCM8 + "
              << sixteen << " PCM16 clips" << std::endl;
    Compositor screen;
    assert(screen.init(arc) && screen.compose(game));
    auto checksum = [&]() {
        return ocha::runtime::fnv1a(reinterpret_cast<const u8 *>(screen.output.pixels.data()),
                                    u32(screen.output.pixels.size() * 4));
    };
    auto splash = checksum();
    for (int i = 0; i < 16 && game.stop != Stop::Buttons; ++i)
        assert(game.advance());
    assert(game.stop == Stop::Buttons && screen.compose(game));
    game.time += 1200;
    assert(screen.compose(game));
    auto firstTitle = checksum();
    game.time += 3000;
    assert(screen.compose(game));
    assert(firstTitle != splash && firstTitle != checksum());
    assert(game.buttons.size() == 3 && game.buttons.front().hit(50, 352));
    assert(game.advance(0));
    for (unsigned i = 0; i < 16 && game.stop != Stop::Interruptible; ++i)
        assert(game.advance());
    assert(game.stop == Stop::Interruptible && screen.compose(game) && !screen.movies.empty());
    auto frame = checksum();
    game.time += 900;
    assert(screen.compose(game) && frame != checksum());
    auto &movie = *screen.movies.begin()->second.second;
    assert(movie.frame > 0 && !movie.finished);
    std::cout << "PASS Taskforce off-screen title movement, hit testing and additive movie layer"
              << std::endl;
}
