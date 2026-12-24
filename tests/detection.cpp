#include "detection.hpp"
#include <cassert>
#include <iostream>
#include <type_traits>

namespace fs = std::filesystem;
using namespace ocha::detection;

template <typename T>
concept DetectorOption = requires(T option) { ocha_create_detector(".arc", "test", option); };
static_assert(DetectorOption<OchaStrategy>);
static_assert(!DetectorOption<bool (*)(const void *, size_t)>);
static_assert(!DetectorOption<decltype([] { return true; })>);
static_assert(std::is_trivially_copyable_v<OchaDetector>);

int main(int argc, char **argv) {
    assert(argc == 2);
    const string dir = argv[1];
    fs::create_directories(fs::path(dir) / "nested");
    auto write = [&](const char *file, const string &bytes) {
        std::ofstream out(fs::path(dir) / file, std::ios::binary);
        out << bytes;
        assert(out);
    };
    write("nested/Game.ARC", string("ARC\0", 4) + string(5000, 'x') + "needle" +
                             string(14000, 'z') + "END!");
    write("nested/Config.INI", "ok");
    write("config.ini", "wrong folder");
    write("nested/start.p8.png", "PNG!");
    write("fallback.dat", "DAT");

    const std::vector<Detector> primary{
        Detector(ocha_create_detector("Game.arc", "paired", ocha_signature("ARC\0"),
                                      ocha_companion("config.ini"))),
        Detector(ocha_create_detector(".dat", "fallback", ocha_min_size(3))),
    };
    const std::vector<Detector> content{
        Detector(ocha_create_detector(".arc", "text", ocha_contains("needle"))),
    };
    const std::vector<Detector> trailer{
        Detector(ocha_create_detector(".arc", "end", ocha_tail(4), ocha_signature("END!"))),
    };
    const std::vector<Detector> compound{
        Detector(ocha_create_detector(".p8.png", "image", ocha_signature("PNG"), ocha_min_size(4))),
    };
    Plan plan;
    plan.add(0, primary);
    plan.add(1, content);
    plan.add(2, trailer);
    plan.add(3, compound);
    for (size_t i = 4; i < 100; ++i) plan.add(i, content);

    Scan scan(plan, dir, 100);
    for (int i = 0; i < 10000; ++i) scan.visit("image/" + std::to_string(i) + ".png");
    scan.visit("../nested/Game.ARC");
    assert(scan.opens == 0);
    scan.visit("nested/Game.ARC");
    assert(scan.opens == 1 && scan.headReads == 1 && scan.tailReads == 1);
    assert(!scan.matches[0].rule && scan.matches[2].rule->tag == "end");
    for (size_t i = 4; i < 100; ++i) assert(scan.matches[i].rule->tag == "text");
    scan.visit("fallback.dat");
    scan.visit("nested/Config.INI");
    scan.visit("nested/start.p8.png");
    scan.finish();
    assert(scan.matches[0].entry == "nested/Game.ARC");
    assert(scan.matches[3].rule->tag == "image");
    assert(scan.opens == 4 && scan.headReads == 2 && scan.tailReads == 1);

    assert(string_view(listFiles(scan.fileIndex, ".p8.png")) == "nested/start.p8.png\n");
    assert(string_view(listFiles(scan.fileIndex, "START.P8.PNG")) == "nested/start.p8.png\n");
    assert(string_view(listFiles(scan.fileIndex, "other.png")).empty());
    assert(string_view(listFiles(scan.fileIndex, ".ARC")) == "nested/Game.ARC\n");
    assert(scan.opens == 4);

    assert(string_view(listFiles(scan.fileIndex, "")).empty());
    Scan bare(plan, dir, 100);
    bare.visit("Root.1/HD/Scenario/0000");
    bare.visit("Root.1/HD/BV0200");
    bare.visit("Root.1/HD/BV0200.xs2");
    bare.visit("../HD/0000");
    assert(string_view(listFiles(bare.fileIndex, "")) ==
           "Root.1/HD/Scenario/0000\nRoot.1/HD/BV0200\n");
    assert(string_view(listFiles(bare.fileIndex, "bv0200")) == "Root.1/HD/BV0200\n");
    assert(!listFiles(bare.fileIndex, nullptr) && bare.opens == 0);

    Scan other(plan, dir, 100);
    other.visit("config.ini");
    other.visit("nested/Game.ARC");
    other.visit("fallback.dat");
    other.finish();
    assert(other.matches[0].entry == "fallback.dat");

    Scan reversed(plan, dir, 100);
    reversed.visit("nested/Config.INI");
    reversed.visit("fallback.dat");
    reversed.visit("nested/Game.ARC");
    reversed.finish();
    assert(reversed.matches[0].entry == "nested/Game.ARC");
    // A matching basename must not satisfy a rule for a different directory.
    const std::vector<Detector> paths{
        Detector(ocha_create_detector("other/game.arc", "other")),
        Detector(ocha_create_detector("nested/game.arc", "nested")),
    };
    Plan byPath;
    byPath.add(0, paths);
    Scan qualified(byPath, dir, 1);
    qualified.visit("nested/Game.ARC");
    assert(qualified.matches[0].rule == &paths[1]);
    assert(qualified.opens == 1 && qualified.headReads == 0 && qualified.tailReads == 0);

    const std::vector<Detector> prefix{
        Detector(ocha_create_detector(".bin", "front", ocha_signature("ABCD"), ocha_min_size(4))),
    };
    const std::vector<Detector> suffix{
        Detector(ocha_create_detector(".bin", "back", ocha_tail(4), ocha_signature("CDEF"), ocha_min_size(4))),
    };
    Plan split;
    split.add(0, prefix);
    split.add(1, suffix);
    write("overlap.bin", "ABCDEF");
    Scan overlap(split, dir, 2);
    overlap.visit("overlap.bin");
    assert(overlap.matches[0].rule && overlap.matches[1].rule);
    assert(overlap.opens == 1 && overlap.headReads == 1 && overlap.tailReads == 1);

    write("small.bin", "CDEF");
    Scan small(split, dir, 2);
    small.visit("small.bin");
    assert(!small.matches[0].rule && small.matches[1].rule);
    assert(small.opens == 1 && small.headReads == 1 && small.tailReads == 0);
    write("short.bin", "DEF");
    Scan tooShort(split, dir, 2);
    tooShort.visit("short.bin");
    assert(!tooShort.matches[0].rule && !tooShort.matches[1].rule);
    std::cout << "PASS 100 modules, 10000 unrelated paths, one shared header and tail, "
                 "companion order, compound suffixes and priority\n";
}
