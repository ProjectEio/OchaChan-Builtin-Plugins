// Assertions against the original pinned project data, independent of host notifications.
#include "construct/src/events.hpp"
#include "nitroplus/src/script.hpp"
#include "pygame/src/machine.hpp"
#include "livemaker/src/lsb.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
namespace fs = std::filesystem;

static void pong(const fs::path &book) {
    std::ifstream input(book / "pong.py", std::ios::binary);
    std::string src(std::istreambuf_iterator<char>{input}, {});
    pygame::Machine vm;
    assert(vm.open(src));
    auto player = vm.vars.at("player").rect, ball = vm.vars.at("ball").rect;
    assert(player && ball && vm.out.width == 1280 && vm.out.height == 960);
    int origin = player->y;
    vm.key(vm.upKey, true);
    for (int i = 0; i < 10; ++i)
        assert(vm.step());
    assert(player->y == origin - 60);
    vm.key(vm.upKey, false);
    assert(vm.step() && player->y == origin - 60);
    // Arrange contacts in the running upstream game. Only its own script can
    // reverse velocity or respawn at the centre.
    ball->x = player->x - ball->w;
    ball->y = player->y + 20;
    vm.vars.at("ball_speed_x") = 7;
    assert(vm.step() && vm.vars.at("ball_speed_x").n == -7);
    ball->x = 2;
    assert(vm.step() && ball->x == 625 && ball->y == 465);
    assert(vm.out.pixels[480 * 1280 + 640] == 0xffc8c8c8);
    std::cout << "PASS Pong movement, key-up, paddle collision, serve and pixel" << std::endl;
}

static void snake(const fs::path &book) {
    ocha::playback::Resources arc;
    for (auto &item : fs::recursive_directory_iterator(book)) {
        if (!item.is_regular_file())
            continue;
        auto rel = fs::relative(item.path(), book).generic_string();
        arc.files[ocha::playback::resourceName(rel)] = {item.path().string(), 0,
                                                        uint32_t(item.file_size())};
    }
    construct::Game vm;
    assert(vm.open(arc, "project.c3proj"));
    auto bodyCount = [&]() {
        return std::count_if(vm.objects.begin(), vm.objects.end(),
                             [](auto &o) { return o.type == "snakebody" && !o.dead; });
    };
    assert(bodyCount() == 1);
    assert(vm.step(0, 37) && vm.first("snakehead")->angle == 0);
    for (int i = 0; i < 20; ++i)
        assert(vm.step(.1));
    assert(vm.variables.at("score") == 1 && bodyCount() == 2);
    assert(vm.first("snakehead")->x == 136);
    assert(vm.step(0, 38) && vm.first("snakehead")->angle == 270);
    for (int i = 0; i < 12; ++i)
        assert(vm.step(.1));
    assert(!vm.variables.at("ismoving") && vm.pending.size() == 1);
    for (int i = 0; i < 21; ++i)
        assert(vm.step(.1));
    assert(vm.variables.at("ismoving") && vm.variables.at("score") == 0 && bodyCount() == 1);
    std::cout
        << "PASS Construct key condition, timed movement, growth, wall collision and delayed reset"
        << std::endl;
}
static void nitro(const fs::path &root) {
    nitroplus::Program p;
    for (std::string name : {"nss/boot.nss", "nss/gfx.nss", "nss/ui.nss"}) {
        auto path = root / "nss-original/data/Book" / name;
        p.files[name] = {path.string(), 0, unsigned(fs::file_size(path))};
    }
    assert(p.compile("nss/boot.nss"));
    using VM = nitroplus::Machine;
    VM m;
    assert(m.start(p) && m.state == VM::Key);
    auto initial = m.layers();
    assert(initial.size() == 2 && initial.back().rgb == 0xff0000);
    assert(initial.front().bounds.w == 1280 && initial.front().bounds.h == 720);
    assert(m.confirm() && m.layers().size() == 1);
    assert(m.confirm() && m.layers().front().bounds.x == 540);
    assert(m.confirm() && m.state == VM::Animating);
    assert(m.advance(1500));
    auto faded = m.layers();
    assert(faded.size() == 2 && faded[0].opacity == .5f && faded[1].opacity == .5f);
    assert(m.advance(1500) && m.layers().empty() && m.state == VM::Key);
    assert(m.confirm());
    auto moved = m.layers();
    assert(moved.size() == 2 && moved[0].bounds.x == 32 && moved[1].bounds.x == 64);
    assert(m.confirm() && m.state == VM::Selecting);
    assert(m.hit(255, 255) == 0 && m.hit(256, 256) == -1);
    assert(m.confirm(0) && m.state == VM::Selecting);
    assert(m.hit(64, 64) == 0 && m.hit(192, 192) == -1);
    assert(m.confirm(0) && m.state == VM::Done);
    std::cout << "PASS NitroSharp manual tests, hierarchy, fade, aliases and cropped hit targets" << std::endl;
}
int main(int argc, char **argv) {
    assert(argc == 2);
    const fs::path root = argv[1];
    nitro(root);
    std::ifstream chapter(root / "live-incomplete/data/Book/00000001.lsb", std::ios::binary);
    ocha::playback::Bytes bytes(std::istreambuf_iterator<char>{chapter}, {});
    livemaker::Chart chart;
    assert(chart.load(bytes) && chart.code.size() == 11);
    auto &pages = chart.code.at(8).scenario.pages;
    assert(chart.labels.at(3) == 3 && chart.labels.at(6) == 6);
    assert(pages.size() == 6 && pages.front().color == 0xff008000);
    assert(pages[2].text.starts_with(pages[1].text) && pages[2].text.size() > pages[1].text.size());
    std::cout << "PASS original LSB jump targets, TpWord pages and CREATECG" << std::endl;
    pong(root / "pong/data/Book");
    snake(root / "c3-original/data/Book");
}
