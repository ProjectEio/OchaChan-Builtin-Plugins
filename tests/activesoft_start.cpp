// Optional. Accepts an unmodified A98SYSTEM export split in two directories.
// This exercises real bytecode through the normal VM and reports only counters.
#include "formats.hpp"
#include "../plugins/activesoft/src/renderer.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
using namespace activesoft;
namespace fs = std::filesystem;
int main(int argc, char **argv) {
    assert(argc == 3);
    Program p;
    for (int i = 1; i < argc; ++i)
        for (auto &it : fs::directory_iterator(argv[i]))
            if (it.is_regular_file()) {
                auto key = lower(it.path().filename().string());
                assert(!p.files.contains(key));
                p.put(key, {it.path().generic_string(), 0, u32(it.file_size())});
            }
    assert(p.parse(p.read("start.hgo")));
    Player ready;
    assert(ready.begin(p));
    while (ready.calls.size() > 1)
        assert(ready.execute() && !ready.shown);
    assert(ready.resident.size() == 14 && ready.imports.size() == 15 &&
           ready.screen.pages.pixels > 1000000);
    auto run = [&](const string &unit, const string &fn) {
        Player test = ready;
        test.pop();
        assert(test.push(p.routine(unit, fn)));
        return test;
    };
    unsigned menus = 0, arms = 0;
    auto select = [&](const string &module, const string &function, vector<int> results) {
        auto test = run(module, "$" + function);
        if (!test.step() || test.choices.size() != results.size()) {
            std::cerr << module << " " << function << " choices=" << test.choices.size() << " "
                      << test.reason << std::endl;
            std::abort();
        }
        ++menus;
        for (int n = 0; n < int(results.size()); ++n) {
            auto fork = test;
            assert(!fork.step(n) && fork.ended && fork.value == results[n]);
            assert(fork.mark.count == 1 && fork.mark.answers[0] == n);
            ++arms;
        }
    };
    select("1stday", "masaka", {1, 2});
    select("1stday", "dinner", {1, 2, 3});
    for (auto fn : {"mornin", "tatigiki", "houkago", "mcmahi", "iiwake"})
        select("2ndday", fn, {1, 2});
    select("kasu1_5", "tansaku", {1, 2});
    select("kosuzu", "burabura", {1, 2});
    select("kosuzu", "kosuafter", {1, 2});
    select("main2_4", "sawasawa", {1, 0});
    select("mina_hpy", "shower", {1, 2});
    select("o_cgmode", "cgmode_main", {0, 1, 2, 3, -1});
    select("omake", "omake_main", {0, 1, 2, 3, -1});
    select("start", "sel_se01", {2, 1, 3, 6, 5});
    select("start", "sel_sel_clear", {3, 0, 1, 2});
    select("sub1_3", "first", {1, 2});
    select("sub2_4", "second", {1, 2});
    select("sub3_5", "third", {1, 2});
    select("sub3_5", "mesi", {1, 2});
    select("sysmsg", "askyesno", {1, 0});
    auto title = run("start", "$make_menu_title_fast");
    unsigned blends = 0;
    while (title.step()) {
        assert(title.choices.empty());
        if (!title.screen.threshold || title.waitMs == 0)
            continue;
        if (!title.scene.fadeMs)
            continue;
        Image first, mid, last;
        Canvas::render(title, first, 0);
        Canvas::render(title, mid, .5f);
        Canvas::render(title, last, 1);
        assert(first.rgba != mid.rgba && mid.rgba != last.rgba);
        assert(title.screen.visible && last.rgba == title.screen.visible->rgba);
        assert(std::all_of(first.rgba.begin(), first.rgba.end(),
                           [&](auto c) { return c == title.screen.previousColor; }));
        for (int y = 0; y < 480; ++y)
            for (int x = 0; x < 640; ++x) {
                auto i = y * 640 + x;
                auto amount = title.screen.threshold->rgba[i] & 255;
                if (amount > 160)
                    assert(mid.rgba[i] == first.rgba[i]);
                if (amount < 96)
                    assert(mid.rgba[i] == last.rgba[i]);
            }
        ++blends;
    }
    assert(blends == 1);

    std::cout << "menus=" << menus << " arms=" << arms << " title=" << title.ended
              << " waits=" << title.waits << " reason=" << title.reason
              << " mask=" << bool(title.screen.threshold)
              << " visible=" << bool(title.screen.visible) << std::endl;
    assert(title.ended && title.screen.visible && title.screen.threshold);
    Player vm;
    assert(vm.begin(p));
    unsigned frames = 0, restores = 0;
    set<u32> pixels;
    while (vm.step()) {
        if (!vm.choices.empty())
            break;
        for (float t : {0.f, .25f, .5f, .75f, 1.f}) {
            Image rgba;
            Canvas::render(vm, rgba, t);
            Canvas::sprites(vm, rgba, 0);
            pixels.insert(
                ocha::runtime::fnv1a((const u8 *)rgba.rgba.data(), u32(rgba.rgba.size() * 4)));
            ++frames;
        }
        if (vm.scene.fadeMs || vm.mark.page == 33) {
            Player replay;
            assert(replay.restore(p, {}, vm.mark));
            assert(vm.elapsed == replay.elapsed && vm.cycles == replay.cycles &&
                   vm.scene.background == replay.scene.background);
            assert(vm.calls.size() == replay.calls.size() &&
                   vm.calls.back().pc == replay.calls.back().pc);
            ++restores;
        }
    }
    std::cout << "renders=" << frames << " distinct=" << pixels.size() << " restores=" << restores
              << std::endl;
    assert(vm.waits == 67 && vm.elapsed == 8060 && restores >= 5 && pixels.size() > 7);
    assert(!vm.ended && p.failure.find("bgm02.wav") != string::npos);
    std::cout << "main: units=" << p.modules.size() << " pages=" << vm.mark.page
              << " waits=" << vm.waits << " elapsed=" << vm.elapsed
              << " images=" << p.pictures.size() << " audio=" << p.sounds.size()
              << " heap=" << vm.screen.pages.pixels << " slots=" << vm.screen.pages.bitmaps.size()
              << " callbacks=" << vm.resident.size() << " ended=" << vm.ended
              << " cycles=" << vm.cycles << " reason=" << vm.reason << " error=" << p.failure
              << "\n";
    return 0;
}
