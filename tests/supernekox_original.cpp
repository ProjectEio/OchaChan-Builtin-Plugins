// Optional interoperability test on unmodified files in the official sc0716 update.
// Argument is its Data folder. No images or script text are copied to the test tree.
#include "formats.hpp"
#include "../plugins/supernekox/src/machine.hpp"
#include <cassert>
#include <iostream>

int main(int argc, char **argv) {
    using namespace supernekox;
    using namespace ocha::pack;
    assert(argc == 2);
    const string root = string(argv[1]) + "/";
    const string path = root + "START_UP.SNX";
    Program program;
    assert(program.parse(Entry{path, 0, u32(fileSize(path))}.read()));
    assert(program.fingerprint == 0xe6462eafu);
    assert(program.boot.first == 158 && program.boot.width == 800 && program.boot.height == 600);
    size_t scripts = 0, members = 0, rows = 0;
    const map<string, u32> sums = {{"SYSTEM", 0x5e96f431},  {"SCMAIN2", 0xca8bc673},
                                   {"SCMAIN3", 0x38b63964}, {"SCMAIN4", 0x1ebb4394},
                                   {"SCMAIN6", 0xadb161be}, {"SCMAIN7", 0xf889c74f},
                                   {"SCREP", 0x5561d9ab},   {"SC_V1000", 0x51a8e2a3}};
    vector<string> names = {"HELPTEXT", "SCSCG2"};
    for (auto &[key, hash] : sums) {
        names.push_back(key);
        if (key.starts_with("SCMAIN") || key == "SCREP")
            names.push_back(key + "_RB");
    }
    for (auto &stem : names) {
        string name = stem + ".gpc";
        auto &pack = program.archives[lower(name)];
        assert(mountArchive<mountSuperNekoXGpc7>((root + name).c_str(), pack));
        u32 checksum = 2166136261u;
        for (size_t i = 0; i < pack.entries.size(); ++i) {
            Bytes blob;
            assert(readSlot(pack, i, blob));
            ++members;
            for (u8 c : blob)
                checksum = (checksum ^ c) * 16777619u;
            if (blob.size() > 3 && !memcmp(blob.data(), "SNX", 3)) {
                if (!program.script({lower(name), int(i)})) {
                    std::cerr << "Invalid script in " << name << '#' << i << std::endl;
                    return 1;
                }
                ++scripts;
            }
            if (stem.ends_with("_RB")) {
                const auto *text = program.table({lower(name), int(i)});
                if (!text || text->empty() || text->back() != "end") {
                    std::cerr << "Invalid record table in " << name << '#' << i << std::endl;
                    return 1;
                }
                rows += text->size() - 1;
            }
        }
        if (sums.contains(stem))
            assert(sums.at(stem) == checksum);
    }
    std::cout << "PASS Gpc7 " << members << " slots, " << scripts << " SNX modules and " << rows
              << " records" << std::endl;
    assert(scripts == 337 && members == 699 && rows == 43700);
    // The update is a patch, not a self-contained game. Test its real entry
    // separately from the individual instructions below.
    Player boot;
    boot.begin(program);
    assert(boot.run() && boot.frames.back().pc == 405);
    bool advanced=boot.step();
    std::cout<<"SNX bootstrap pc="<<boot.fault<<" opcode="<<std::hex<<boot.opcode<<std::dec
             <<" cycles="<<boot.cycles<<" globals="<<boot.global.size()
             <<" files="<<boot.profile.files.size()<<" error="<<program.error<<std::endl;
    assert(!advanced && !boot.ended && boot.opcode==0x70 && boot.fault==2936);
    assert(boot.profile.files.size()==1 && boot.profile.files.begin()->second.size()>=15);
    assert(!Player::validate(program) && program.error.find("sysdata.gpc #9")!=string::npos);
    Player terminal;
    terminal.program = &program;
    terminal.frames.emplace_back(*program.script({"system.gpc", 28}));
    assert(!terminal.step() && terminal.ended);
    // Actual dynamic GPC path construction, binding, indexed read and
    // substitution in SYSTEM slot 7, with explicit local input parameters.
    Player read;
    read.program = &program;
    read.frames.emplace_back(*program.script({"system.gpc", 7}));
    auto &context = read.frames.back();
    context.locals = {{22, 2}, {301, 1}, {21, 0}};
    context.pc = 0x907;
    for (auto op : {0x64u, 0x70u, 0x74u, 0x64u})
        assert(read.run() && read.opcode == op);
    assert(read.strings.at(800) == program.records.at({"scmain2_rb.gpc", 0})[0]);
    // For an isolated page decoder test, supply the rows selected by the
    // actual preceding call. Do not stub any callback in the production VM.
    size_t menus = 0, targets = 0, pages = 0, formatted = 0, writes = 0, rubyRuns = 0;
    for (const auto &[key, unit] : program.scripts) {
        auto stem = key.first.substr(0, key.first.size() - 4);
        auto it = program.records.find({stem + "_rb.gpc", key.second});
        if (it == program.records.end())
            continue;
        const auto &records = it->second;
        vector<bool> touched(records.size() - 1, false);
        for (size_t pos = unit.first; pos + 12 < unit.last; ++pos) {
            auto *p = unit.bytes.data() + pos;
            if (memcmp(p, "\x06\x02\xe7\x03\x7f\x00", 6) || (p[6] != 16 && p[6] != 17))
                continue;
            Player vm;
            vm.program = &program;
            vm.frames.emplace_back(unit);
            Cursor in{unit, pos + 1};
            int id = 0, cmd = 0, index = 0, count = 0, pad = 0;
            assert(vm.expr(in, id) && id == 999 && vm.expr(in, cmd) && vm.expr(in, index) &&
                   vm.expr(in, count) && vm.expr(in, pad) && pad == 0 && index >= 0);
            bool message = cmd == 16;
            assert(message ? count == 0 : cmd == 17 && (count == 2 || count == 3));
            if (message)
                count = 1;
            vm.putString(27, "Test");
            vm.putString(11, "Test");
            for (int i = 0; i < count; ++i) {
                size_t row = size_t(index + i);
                assert(row < touched.size() && !touched[row]);
                touched[row] = true;
                assert(vm.putString((message ? 800 : 801) + i, records[row]));
            }
            size_t pc = in.pos;
            Player::Interaction event;
            assert(in.byte() == (message ? 0x9a : 0x0b));
            assert(message ? vm.message(in, event) : vm.menu(in, event));
            assert(unit.boundary(pc, in.pos));
            if (message) {
                ++pages;
                if (vm.render(event))
                    ++formatted;
                rubyRuns += std::count(vm.text.begin(), vm.text.end(), Typeset::ruby);
                continue;
            }
            ++menus;
            assert(vm.render(event) && vm.choices.size() == size_t(count));
            for (int i = 0; i < count; ++i) {
                const auto &choice = vm.choices[i];
                assert(choice.label == records[index + i] && choice.result >= int(in.pos));
                ++targets;
                if (!unit.bytes[choice.result]) {
                    vm.frames.back().pc = choice.result;
                    assert(vm.run());
                    ++writes;
                }
            }
        }
        assert(std::find(touched.begin(), touched.end(), false) == touched.end());
    }
    std::cout << "PASS isolated SNX " << pages << " pages, " << formatted << " formatted, " << menus
              << " menus and " << targets << " destinations, " << writes << " entry assignments"
              << std::endl;
    assert(menus == 79 && targets == 168 && pages == 43532 && formatted == pages && writes == 168 &&
           rubyRuns == 59);
}
