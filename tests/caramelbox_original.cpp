#include "../plugins/caramelbox/src/canvas.hpp"
#include <iostream>
#include <cassert>
int main(int argc, char **argv) {
    using namespace caramel;
    assert(argc == 2);
    Program g;
    auto check = [&](bool ok) {
        if (!ok) {
            cerr << g.error << endl;
            abort();
        }
    };
    check(g.mount(argv[1]));
    cout << "files=" << g.files.size() << endl;
    check(g.compile());

    cout << "text pages=" << g.type.prepared.size() << " glyphs=" << g.type.glyphs
         << " ruby=" << g.type.annotations << " custom=" << g.type.custom << endl;
    check(Player::verify(g));
    cout << "Native references images=" << g.images.size() << " sounds=" << g.sounds.size()
         << " portraits=" << g.actors.size() << " animations=" << g.animations.size() << endl;
    Flow start;
    check(start.begin(g));
    vector<Flow> pending = {start};
    unsigned ends = 0, menus = 0, pages = 0;
    set<pair<string, u32>> seen;
    uint64_t executed = 0;
    while (!pending.empty()) {
        Flow vm = std::move(pending.back());
        pending.pop_back();
        while (auto in = vm.next()) {
            seen.emplace(vm.unit->file, vm.at);
            pages += in->op == Op::Message;
            if (in->op == Op::Choice) {
                ++menus;
                for (size_t i = 1; i < vm.choices.size(); ++i) {
                    auto child = vm;
                    assert(child.choose(int(i)));
                    pending.push_back(std::move(child));
                }
                assert(vm.choose(0));
            }
        }
        if (!vm.ended || !vm.error.empty()) {
            cerr << "flow error " << vm.error << " unit=" << vm.unit->file << " pc=" << vm.at
                 << " choices=" << vm.mark.count << endl;
            return 5;
        }
        ++ends;
        executed += vm.executed;
    }
    cout << "flow ends=" << ends << " menus=" << menus << " pages=" << pages
         << " locations=" << seen.size() << " executed=" << executed << endl;

    Player first;
    assert(first.begin(g));
    vector<pair<Player, int>> search;
    search.emplace_back(std::move(first), -1);
    set<pair<string, u32>> frames;
    unsigned completed = 0, textCount = 0, animated = 0, replayed = 0;
    Canvas canvas, control;
    while (!search.empty()) {
        auto [vm, pick] = std::move(search.back());
        search.pop_back();
        while (vm.step(pick)) {
            pick = -1;
            vm.dwell = 1300 + (vm.mark.page % 9) * 240;
            if (!vm.choices.empty()) {
                for (size_t j = 1; j < vm.choices.size(); j++)
                    search.emplace_back(vm, int(j));
                pick = 0;
            }
            if (!frames.emplace(vm.unit->file, vm.at).second)
                continue;
            float ms = (vm.delay ? vm.delay : vm.dwell) * .5f;
            if (!canvas.render(vm, ms)) {
                cerr << "render failed " << vm.unit->file << " +" << vm.at << endl;
                return 3;
            }
            assert(canvas.frame.size() == 800 * 600);
            textCount += vm.message != nullptr;
            animated += bool(vm.duration());
            if (frames.size() % 301 == 0 || !vm.choices.empty()) {
                Player loaded;
                assert(loaded.restore(g, "", vm.mark));
                assert(loaded.pc == vm.pc && loaded.globals == vm.globals &&
                       loaded.locals == vm.locals && loaded.text == vm.text);
                assert(loaded.choices.size() == vm.choices.size() && loaded.rng == vm.rng &&
                       loaded.day == vm.day);
                assert(control.render(loaded, ms) && control.frame == canvas.frame);
                ++replayed;
            }
            if (frames.size() % 1000 == 0)
                cout << "rendered=" << frames.size() << " routes=" << completed << endl;
        }
        if (!vm.ended || !vm.error.empty()) {
            cerr << vm.error << endl;
            return 2;
        }
        assert(vm.day == 7);
        ++completed;
    }
    cout << "PASS Caramel BOX native routes=" << completed << " frames=" << frames.size()
         << " text=" << textCount << " moving=" << animated << " replay=" << replayed << endl;
    assert(completed == 480 && textCount >= 6000 && replayed >= 25);

    unsigned faces = 0;
    for (auto &[k, e] : g.files) {
        auto name = k.substr(0, k.size() - 4);
        if (k.ends_with(".ogg") || k.ends_with(".wav"))
            check(g.audio(name));
        if (k.ends_with(".png")) {
            check(g.image(name) != nullptr);
            if (name.size() >= 5 && name[3] >= '0' && name[3] <= '9' && name[4] >= '0' &&
                name[4] <= '9' &&
                g.files.contains(name.substr(0, 3) + "_" + name.substr(5) + ".png")) {
                check(g.portrait(name) != nullptr);
                ++faces;
            }
        }
        if (k.ends_with(".anb"))
            check(g.animation(name) != nullptr);
    }
    cout << "images=" << g.images.size() << " sounds=" << g.sounds.size() << " faces=" << faces
         << " animations=" << g.animations.size() << endl;
    unsigned count = 0;
    for (auto &[key, u] : g.scripts)
        count += unsigned(u.instructions.size());
    cout << "Caramel scripts=" << g.scripts.size() << " instructions=" << count << endl;
    assert(g.scripts.size() == 10 && g.animations.size() == 18 && faces == 287);
    assert(g.images.size() == 787 && g.sounds.size() == 2226);
    Player rapid;
    assert(rapid.begin(g));
    while (rapid.step(rapid.choices.empty() ? -1 : 0)) {
        if (rapid.mark.page % 109 == 0)
            assert(canvas.render(rapid, 0));
    }
    assert(rapid.ended && rapid.day == 7 && rapid.error.empty());
    cout << "PASS SCB rapid input pages=" << rapid.mark.page << endl;
}
