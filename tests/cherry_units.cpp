// Read the original directory of independently published SCW files. Only
// structural metadata and counts are printed. No text is extracted.
#include "formats.hpp"
#include "../plugins/cherry/src/scenario.hpp"
#include <filesystem>
#include <iostream>
#include <cassert>
namespace fs = std::filesystem;
int main(int argc, char **argv) {
    using namespace cherry;
    assert(argc == 2 || argc == 3);
    Script program;
    if (argc == 3)
        program.put("caller.bmp", {argv[2], 0, u32(fileSize(argv[2]))});
    unsigned valid = 0, failed = 0, plain = 0, config = 0, labels = 0, terms = 0, ifBlocks = 0,
             menus = 0, options = 0, lines = 0;
    for (auto &f : fs::directory_iterator(argv[1])) {
        if (lower(f.path().extension().string()) != ".scw")
            continue;
        auto src = Entry{f.path().generic_string(), 0, u32(f.file_size())}.read();
        Directory3 index;
        Module mod;
        if (!index.index(src, mod)) {
            if (++failed < 6)
                std::cerr << "invalid " << f.path().stem().string() << " after " << mod.code.size()
                          << " commands, " << index.text.size() << " text entries and "
                          << index.labels.size() << " labels\n";
            continue;
        }
        ++valid;
        config += mod.configuration;
        if (index.bind(src, mod)) {
            ++plain;
            assert(program.add(f.path().filename().string(), src));
        }
        labels += index.labels.size();
        terms += mod.code.size();
        for (auto &word : mod.code) {
            ifBlocks += word.op == 0x50;
            menus += word.op == 0x49;
            options += word.op == 0x4b;
            lines += word.op == 0x20;
        }
    }
    std::cout << "units=" << valid << " readable=" << plain << " config=" << config
              << " instructions=" << terms << " labels=" << labels << " conditions=" << ifBlocks
              << " menus=" << menus << " options=" << options << " lines=" << lines
              << " invalid=" << failed << std::endl;
    // This dataset includes eight public modules with no text region. Test
    // their original commands directly, with explicit inputs for the two
    // routines that read caller-provided values.
    assert(program.modules.size() == 8);
    unsigned clean = 0;
    for (auto &[key, unit] : program.modules) {
        program.entry = key;
        Player vm;
        assert(vm.begin(program));
        for (int i = 0; i < 9; ++i) {
            vm.global[140 + i] = 31 + i;
            vm.local[550 + i] = 47 - i;
        }
        vm.strings[24] = "caller.bmp";
        unsigned displays = 0;
        while (vm.step()) {
            assert(vm.timer);
            ++displays;
        }
        if (key == "antent.scw" && argc == 2) {
            assert(!vm.ended && program.issue.find("caller.bmp") != string::npos);
            program.issue.clear();
            continue;
        }
        assert(vm.ended);
        if (key == "s_hiki.scw")
            for (int i = 0; i < 9; ++i)
                assert(vm.local.at(550 + i) == 31 + i);
        if (key == "s_tugi.scw")
            for (int i = 0; i < 9; ++i)
                assert(vm.global.at(140 + i) == 47 - i);
        if (key == "bgsav.scw" || key == "bgsave.scw")
            assert(vm.strings.at(25) == "caller.bmp");
        if (key == "cgall.scw")
            assert(vm.local.size() == 298);
        if (key == "antent.scw")
            assert(vm.scene.background == "caller.bmp" && displays == 3);
        ++clean;
    }
    assert(valid == 1011 && terms == 247864 && config == 1 && labels == 939 && ifBlocks == 50971 &&
           menus == 36 && options == 209 && lines == 28512 && clean == unsigned(argc == 2 ? 7 : 8));
    std::cout << "PASS executed=" << clean << " missing-image=" << int(argc == 2) << "\n";
    return !valid || failed;
}
