#include "../plugins/e3/src/screen.hpp"
#include "../plugins/shared/runtime/sound.hpp"
#include "e3_fixture.hpp"
#include <cassert>
#include <iostream>
int main() {
    using namespace e3;
    Program game;
    auto add = [&](string dir, const e3_fixture::Files &items) {
        for (auto &[key, data] : items) {
            assert(game.attach("data/" + dir + "/" + lower(key),
                               Entry{"", 0, u32(data.size()), 0,
                                     [data] { return Bytes(data.begin(), data.end()); }}));
        }
    };
    add("scp", e3_fixture::scripts());
    add("bg", e3_fixture::images());
    add("sound", e3_fixture::sound());
    if (!Player::verify(game)) {
        cerr << game.error << endl;
        return 1;
    }
    Player p;
    assert(p.begin(game) && p.step() && p.text == "Start");
    Canvas c;
    assert(c.render(p, 0, false));
    auto red = 0xff0000ffu, blue = 0xffff0000u;
    assert(c.frame[0] == red && c.frame.back() == 0xff606060u);
    assert(c.render(p, 0, true) && c.frame.back() == red);
    assert(p.layers.at("Music").loop && !p.layers.at("Bell").loop);
    assert(p.step() && p.timer == 334);
    assert(c.render(p, 0, false) && c.frame[0] == red);
    assert(c.render(p, 1000. / 6, false));
    auto mid = c.frame[0];
    assert((mid & 255) >= 126 && (mid & 255) <= 129 && (mid >> 16 & 255) >= 126 &&
           (mid >> 16 & 255) <= 129);
    assert(c.render(p, 334, false) && c.frame[0] == blue);
    assert(p.step() && p.timer == 400);
    assert(c.render(p, 0, false) && c.frame[0] == blue);
    assert(c.render(p, 200, false));
    assert(count(c.frame.begin(), c.frame.end(), red) == 1536 &&
           count(c.frame.begin(), c.frame.end(), blue) == 1536);
    assert(c.render(p, 400, false) && c.frame.back() == red);
    assert(p.step() && p.choices.size() == 2 && p.choices[1].x == 460 && p.choices[1].y == 450);
    assert(c.render(p, 0, false) && c.frame[30 * 64 + 20] == 0xff00ff00u);
    assert(p.step(1) && p.text == "Ocean");
    assert(p.step() && p.text == "Return" && p.scenes.contains({5, 1}) && p.cg.contains({1, 2}));
    Player replay;
    assert(replay.restore(game, {}, p.mark) && replay.text == "Return" &&
           replay.layers.at("Music").shown.empty());
    auto invalid = p.mark;
    invalid.answers[0] = 2;
    Player bad;
    assert(!bad.restore(game, {}, invalid));
    assert(!replay.step() && replay.ended);
    Sound mixer;
    mixer.playing = true;
    for (int i : {0, 5}) {
        auto t = make_unique<Track>(mixer.lib);
        assert(t->open(game, "data/sound/song", true));
        t->group = 0;
        t->level = i ? .25f : .5f;
        mixer.tracks[i] = std::move(t);
    }
    mixer.volume[0] = 1;
    mixer.volume[2] = 0;
    float out[2048]{};
    mixer.mix(out, 1024);
    for (auto f : out)
        assert(abs(f - .75f * 8224 / 32768) < .0001f);
    cout << "PASS E3 PNG composition, crossfade, blind, button bounds, flags, replay and "
            "independent track levels"
         << endl;
}
