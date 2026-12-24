// Optional interoperability test. Pass the directory containing taskforce.xml
// and the untouched publisher trial DAT. No media or dialogue are exported.
#include "formats.hpp"
#include "../plugins/taskforce/src/player.hpp"
#include <cassert>
#include <iostream>
int main(int argc, char **argv) {
    using namespace taskforce;
    assert(argc == 2);
    string root = string(argv[1]) + "/";
    string xml = root + "taskforce.xml";
    auto raw = Entry{xml, 0, u32(fileSize(xml))}.read(262144);
    Config config;
    assert(config.parse(string_view(reinterpret_cast<const char *>(raw.data()), raw.size())));
    assert(config.width == 800 && config.height == 600 && config.box.x == 9 && config.box.y == 362);
    assert(config.text.x == 32 && config.text.size == 26 && config.name.size == 22 &&
           config.select.offsetY == -8 && !config.prompt.empty());
    Data data;
    assert(data.mount(root + config.folder + ".dat"));
    u64 expanded = 0;
    unsigned count = 0, empty = 0;
    for (auto &[name, e] : data.files) {
        if (!e.size)
            ++empty;
        if (e.unpack) {
            auto bytes = e.read();
            assert(bytes.size() == e.size);
            ++count;
        }
        expanded += e.size;
    }
    assert(count == 438 && data.files.size() == 8574 && empty == 10 && expanded == 1039052776);
    std::cout << "PASS tskforce " << data.files.size() << " members, " << count << " compressed, "
              << empty << " placeholders, " << expanded << " bytes" << std::endl;
    Assets script;
    if (!script.load(xml, root + config.folder + ".dat")) {
        std::cerr << script.error << std::endl;
        return 1;
    }
    std::cout << "PASS Taskforce " << script.units.size() << " units, " << script.code.size()
              << " statements, " << script.macros.size() << " macros, " << script.labels.size()
              << " labels" << std::endl;
    assert(script.units.size() == 77 && script.code.size() == 19820 &&
           script.macros.size() == 762 && script.labels.size() == 414);
    {
        assert(script.catalog.size() == 44);
        Player shop;
        shop.begin(script);
        assert(shop.advance() && shop.stop == Stop::Delay);
        assert(shop.status("money_set", {"3000", "0"}));
        assert(shop.inventoryDialog("shopmode_buy"));
        assert(shop.selectItem(0) && shop.values.at("_price") == 1000);
        assert(shop.status("minimoney_sub", {"_price"}) && shop.values.at("_money") == 2000);
        assert(shop.status("item_get", {"_item"}) && shop.inventory.size() == 1);
        assert(shop.inventoryDialog("itemmode") && shop.selectItem(0));
        assert(shop.showLine("[_PRICE]", "", "") && shop.text == "1000");
        assert(shop.inventoryDialog("shopmode_sell") && shop.selectItem(0));
        assert(shop.status("item_delete", {"_itemno"}) && shop.inventory.empty());
        assert(shop.status("item_soldout", {"100", "1"}));
        assert(shop.inventoryDialog("shopmode_buy") && shop.displayItems.front().id != 100);
    }
    unsigned videos = 0, frames = 0;
    vector<int> counts;
    for (auto &[path, entry] : script.files) {
        if (!path.ends_with(".mpg"))
            continue;
        Movie movie;
        assert(movie.start(entry.read()));
        for (unsigned i = 1; i < 4000 && !movie.finished; ++i) {
            assert(movie.sample((i + 0.1) * 1000 / movie.fps, false));
        }
        assert(movie.finished && movie.frame > 0);
        counts.push_back(movie.frame+1);
        frames += movie.frame + 1;
        ++videos;
    }
    assert(videos == 18);
    std::cout << "PASS Taskforce " << videos << " MPEG files, " << frames << " frames" << std::endl;
    // Per-file FFprobe frame counts. Some programs end with a B picture.
    sort(counts.begin(),counts.end());
    assert(counts==vector<int>({30,60,60,60,60,64,139,150,185,240,240,240,240,300,300,300,480,809}));
    assert(frames == 3957);
    // The choices and expected counts below are specific to the publisher's
    // trial. No scenario names or exception tables belong to the plugin.
    for (int route = 0; route < 3; ++route) {
        Player vm;
        vm.begin(script, route != 2);
        unsigned pages = 0, waits = 0, buttons = 0, choices = 0, actions = 0;
        bool recovered = false;
        for (unsigned i = 0; i < 12000; ++i) {
            int index = -1;
            if (vm.choiceCount()) {
                ++actions;
                index = 0;
                if (route && vm.stop == Stop::Buttons && vm.buttons.size() >= 4)
                    index = 2;
                if (route && vm.stop == Stop::Options && (choices == 4 || actions == 29))
                    index = 1;
                if (route == 2 && vm.stop == Stop::Options && actions == 63)
                    index = 3;
                if (route == 2 && vm.stop == Stop::Schedule && vm.week.size() < vm.workDays)
                    index = "03133"[vm.week.size()] - '0';
                assert(index >= 0 && index < vm.choiceCount());
            }
            if (!vm.advance(index) || vm.resets)
                break;
            if (vm.stop == Stop::Text)
                ++pages;
            if (vm.stop == Stop::Buttons)
                ++buttons;
            if (vm.stop == Stop::Options)
                ++choices;
            if (vm.stop == Stop::Delay || vm.stop == Stop::Interruptible)
                ++waits;
            if (!recovered && vm.stop == Stop::Schedule && vm.week.size() == 3) {
                Player restore;
                assert(restore.restore(script, vm.mark));
                assert(restore.week == vm.week && restore.values == vm.values &&
                       restore.pc == vm.pc && restore.stop == vm.stop &&
                       restore.voices == vm.voices);
                recovered = true;
            }
        }
        if (!route) {
            assert(!vm.ended && !vm.resets && vm.missing == "voice/s00213.ogg" && pages == 1892);
            assert(!script.files.contains(vm.missing));
            std::cout << "PASS absent recording reported at " << pages << " pages" << std::endl;
        } else if (route == 1) {
            assert(recovered && vm.error.empty() && vm.resets == 1 && !vm.ended &&
                   vm.values.at("global(130)") == 1 && pages == 3120 && waits == 363);
            std::cout << "PASS voiced route returned to entry after " << pages << " pages"
                      << std::endl;
        } else {
            assert(recovered && vm.error.empty() && vm.ended && vm.stop == Stop::Quit &&
                   vm.pc > 0 && vm.pc <= script.code.size());
            auto &ins = script.code[vm.pc - 1];
            assert(ins.op == "quit" &&
                   script.units[ins.source] == "scripts/ending/end_taiken2.txt" && pages == 3695 &&
                   waits == 518 && buttons == 12 && choices == 15);
            std::cout << "PASS voice disabled, final quit, " << pages << " pages, " << waits
                      << " waits, " << buttons << " button menus and " << choices << " choices"
                      << std::endl;
        }
    }
}
