// Original SCR.IFP from the publisher's 080725_SCR update. Only aggregate
// counters are printed. The menu hash is over PC values in answer order.
#include "formats.hpp"
#include "../plugins/winters/src/isd.hpp"
#include "stb_vorbis.c"
#include <cassert>
#include <iostream>

int main(int argc, char **argv) {
    using namespace winters;
    assert(argc == 2 || argc == 3);
    Program program;
    assert(program.scripts(argv[1]));
    auto &u = program.unit;
    assert(program.chapters.size() == 103 && program.registers() && program.gallery.size() == 103);
    assert(u.code.size() == 21801 && u.messages.size() == 13229);
    size_t answers = 0, voiceId = 0, jumps = 0, direct = 0;
    u32 hash = 2166136261u;
    for (size_t i = 0; i < u.code.size(); ++i) {
        auto &cmd = u.code[i];
        if (cmd.op == 0x40) {
            size_t dest;
            assert(u.jump(i, dest) && u.code.at(dest).op == 0x4e);
            ++jumps;
        }
        if (cmd.op == 0x60 && cmd.b != 0xffff)
            assert(cmd.b == voiceId++);
        if (cmd.op != 0x68)
            continue;
        Machine start;
        start.begin(program);
        start.cursor.pc = i;
        assert(start.tick() == Signal::Choice && start.options);
        for (size_t j = 0; j < start.options->answers.size(); ++j) {
            auto vm = start;
            auto target = size_t(vm.options->answers[j].result);
            hash = (hash ^ u32(target)) * 16777619u;
            assert(vm.choose(int(j)) && vm.cursor.pc == target && u.code.at(target).op == 0x4e);
            assert(vm.tick() == Signal::Continue && vm.cursor.pc == target + 1);
            if (u.code.at(target + 1).op == 0x60) {
                assert(vm.tick() == Signal::Dialogue && vm.cursor.pc == target + 2);
                assert(!u.messages.at(vm.instruction().a).empty());
                ++direct;
            }
            ++answers;
        }
    }
    assert(u.menus.size() == 49 && answers == 106 && hash == 0x76c7fc17u);
    assert(jumps == 328 && voiceId == 5572 && direct == 37);
    if (argc == 3) {
        constexpr unsigned id = 3548;
        assert(u.voices.at(id) == "iza_0501");
        assert(program.file(u.voices[id] + ".ogg", Entry{argv[2], 0, u32(fileSize(argv[2]))}));
        size_t location = 0;
        while (location < u.code.size() &&
               (u.code[location].op != 0x60 || u.code[location].b != id))
            ++location;
        assert(location < u.code.size());
        assert(program.clip(u.voices[id], u.media[location]));
        Player player;
        player.game = &program;
        player.run.begin(program);
        player.run.cursor.pc = location;
        assert(player.step() && player.scene.voice == u.voices[id] && !player.text.empty());
        Vorbis lib;
        lib.open = stb_vorbis_open_memory;
        lib.close = stb_vorbis_close;
        lib.rewind = stb_vorbis_seek_start;
        lib.info = stb_vorbis_get_info;
        lib.samples = stb_vorbis_get_samples_float_interleaved;
        Track audio(lib);
        assert(audio.open(program, player.scene.voice, false));
        unsigned decoded = 0;
        while (audio.refill()) {
            decoded += audio.frames;
            audio.cursor = audio.frames;
        }
        assert(decoded);
        std::cout << "PASS ISD voice " << id << " rate=" << audio.rate << " samples=" << decoded
                  << std::endl;
    }
    // This update lacks the graphic pack. Never present it as an installation.
    assert(!program.prepare() && !program.unsupported);
    assert(program.error.find("图像编号") != string::npos);
    std::cout << "PASS 104 ISD scripts, " << u.menus.size() << " menus, " << answers << " targets, "
              << direct << " immediate pages, " << jumps << " jumps and " << voiceId << " voices\n";
}
