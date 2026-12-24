// Publisher trial regression. Inspect the installed files in place, without
// exporting any dialogue, frame data or audio.
#include "../plugins/den/src/canvas.hpp"
#include <cassert>
#include <iostream>

int main(int argc, char **argv) {
    using namespace den;
    assert(argc == 2);
    Program game;
    auto check = [&](bool ok) {
        if (!ok) {
            cerr << game.error << endl;
            abort();
        }
    };
    for (string name : {"adv", "bgm", "script", "se", "sec", "std", "system", "voice"}) {
        name += ".dat";
        check(game.mount(name, string(argv[1]) + "/" + name));
    }
    check(game.compile());
    cout << "Den SDK files=" << game.files.size() << " music=" << game.music.size()
         << " effects=" << game.sounds.size() << " offsets=" << game.offsets.size() << endl;
    check(Player::verify(game));
    assert(game.units.size() == 7 && game.unavailable.size() == 2);
    cout << "reachable images=" << game.pictures.size() << " sounds=" << game.checked.size()
         << endl;
    for (auto &[id, why] : game.unavailable) {
        assert(id.first == 6 && id.second > 0 && why.find("voice/") != string::npos);
    }
    vector<pair<Player, int>> routes;
    Player root;
    root.game = &game;
    routes.emplace_back(root, -1);
    Canvas canvas, control;
    unsigned frames = 0;
    unsigned ends = 0, pages = 0, waits = 0, menus = 0, saves = 0, voiced = 0, dual = 0,
             options = 0, blocked = 0;
    while (!routes.empty()) {
        auto [p, pick] = std::move(routes.back());
        routes.pop_back();
        while (p.step(pick)) {
            pick = -1;
            if (!p.choices.empty()) {
                ++menus;
                for (int i = 0; i < int(p.choices.size()); i++) {
                    if (!p.unavailable(i).empty()) {
                        auto blockedVm = p;
                        assert(!blockedVm.step(i) && !blockedVm.ended && !blockedVm.error.empty());
                        ++blocked;
                        continue;
                    }
                    ++options;
                    if (pick < 0)
                        pick = i;
                    else
                        routes.emplace_back(p, i);
                }
                assert(pick >= 0);
            } else if (p.delay)
                ++waits;
            else {
                assert(!p.text.empty());
                ++pages;
                voiced += !p.buses[1].key.empty();
                dual += !p.buses[2].key.empty();
            }
            float sample = (p.delay ? p.delay : p.duration()) * .5f;
            array<bool, 2> voices = {!p.buses[1].key.empty(), !p.buses[2].key.empty()};
            assert(canvas.render(p, sample, voices) && canvas.frame.size() == 640 * 480);
            ++frames;
            if (!p.choices.empty() || p.mark.page % 113 == 0) {

                Player loaded;
                assert(loaded.restore(game, "", p.mark));
                assert(loaded.mark.page == p.mark.page && loaded.vars == p.vars &&
                       loaded.pc == p.pc && loaded.unit == p.unit && loaded.delay == p.delay &&
                       loaded.text == p.text && loaded.speaker == p.speaker &&
                       loaded.choices.size() == p.choices.size());
                for (size_t i = 0; i < loaded.buses.size(); ++i)
                    assert(loaded.buses[i].key == p.buses[i].key);
                assert(loaded.view.layers.size() == p.view.layers.size());
                for (auto &[id, l] : p.view.layers) {
                    auto &other = loaded.view.layers.at(id);
                    assert(other.age == l.age && other.picture == l.picture &&
                           other.opacity.from == l.opacity.from);
                }
                assert(control.render(loaded, sample, voices) && control.frame == canvas.frame);
                ++saves;
            }
        }
        assert(p.error.empty() && p.ended);
        ++ends;
    }
    cout << "Den routes=" << ends << " pages=" << pages << " timed=" << waits << " menus=" << menus
         << " accessible=" << options << " unavailable=" << blocked << " frames=" << frames
         << " restores=" << saves << " voiced=" << voiced << " dual=" << dual << endl;
    assert(ends == 9 && menus == 4 && options == 12 && blocked == 2 && dual >= 3);

    unsigned damaged = 0;
    for (auto &[k, e] : game.files) {
        if (k.ends_with(".png") || k.ends_with(".bmp")) {
            if (!game.picture(k)) {
                assert(k == "adv/effect/kiri/shippo.png");
                ++damaged;
                game.error.clear();
            }
        }
        if (k.ends_with(".wav") || k.ends_with(".ogg"))
            check(game.audio(k));
    }
    assert(damaged == 1 && game.pictures.size() == 686 && game.checked.size() == 839);
    cout << "PASS Den pictures=" << game.pictures.size() << " sounds=" << game.checked.size()
         << " unused damaged PNG=" << damaged << endl;
}
