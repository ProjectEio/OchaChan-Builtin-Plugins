// Test the publisher's three unmodified script updates without their
// retail media. This exercises the control machine and its persistent data.
// It does not treat any of the patches as a playable installation.
#include "formats.hpp"
#include "../plugins/winters/src/isd.hpp"
#include "stb_vorbis.c"
#include <cassert>
#include <filesystem>
#include <iostream>

using namespace winters;

struct Batch {
    unsigned units, ops, menus, choices, lines, calls, inputs, seen;
};
static void voices(Program &p, const string &path) {
    unsigned count = 0;
    uint64_t frames = 0;
    Vorbis lib;
    lib.open = stb_vorbis_open_memory;
    lib.close = stb_vorbis_close;
    lib.rewind = stb_vorbis_seek_start;
    lib.info = stb_vorbis_get_info;
    lib.samples = stb_vorbis_get_samples_float_interleaved;
    set<string> referenced;
    for (auto &cmd : p.unit.code)
        if (cmd.op == 0x60 && cmd.b != 65535)
            referenced.insert(lower(p.unit.voices[cmd.b]));
    for (auto &e : filesystem::directory_iterator(filesystem::path(path).parent_path() / "voice")) {
        auto name = lower(e.path().filename().string());
        if (!name.ends_with(".ogg"))
            continue;
        auto stem = name.substr(0, name.size() - 4);
        auto audio = e.path().string();
        assert(referenced.contains(stem));
        assert(p.file(name, {audio, 0, u32(fileSize(audio))}));
        string clip;
        assert(p.clip(stem, clip));
        Track t(lib);
        assert(t.open(p, clip, false));
        unsigned samples = 0;
        while (t.refill()) {
            for (unsigned j = 0; j < t.frames * t.channels; ++j)
                assert(isfinite(t.pcm[j]));
            samples += t.frames;
            t.cursor = t.frames;
        }
        assert(samples);
        ++count;
        frames += samples;
    }
    assert(count == 13);
    cout << "Winters audio files=" << count << " samples=" << frames << endl;
}
static void test(const string &path, const Batch &batch) {
    Program p;
    assert(p.scripts(path) && p.registers());
    assert(p.chapters.size() + 1 == batch.units && p.gallery.size() == batch.calls);
    assert(p.unit.code.size() == batch.ops && p.unit.menus.size() == batch.menus);
    size_t count = 0;
    for (auto &[pc, m] : p.unit.menus)
        count += m.answers.size();
    assert(count == batch.choices && p.unit.messages.size() == batch.lines);
    Routes initial;
    assert(initial.inspect(p) && initial.verifiedChapters == batch.calls);
    assert(initial.menus == batch.menus - (p.openTests ? 1 : 0));
    vector<u8> seen(p.unit.code.size());
    set<size_t> menus;
    unsigned answers = 0, pages = 0;
    for (unsigned pass = 0; pass < 2000; ++pass) {
        Machine vm;
        vm.begin(p);
        vm.global = unpackValues(p, packValues(p, p.profile));
        unsigned seed = pass;
        while (!vm.ended) {
            assert(vm.ticks < 90000);
            auto action = vm.tick();
            assert(action != Signal::Invalid);
            if (action == Signal::Choice) {
                menus.insert(vm.at.pc);
                seed = 1664525u * seed + 1013904223u;
                auto n = vm.options->answers.size();
                size_t pick = pass == 0 ? 0 : pass == 1 ? n - 1 : (seed >> 8) % n;
                assert(vm.choose(int(pick)));
                ++answers;
            } else if (action == Signal::Dialogue && !seen[vm.at.pc]) {
                seen[vm.at.pc] = 1;
                ++pages;
            }
        }
        assert(vm.titleSeen && vm.caller.unit == 0);
        p.profile = std::move(vm.global);
    }
    assert(menus.size() == batch.menus && answers == batch.inputs && pages == batch.seen);
    Routes replay;
    assert(replay.inspect(p, p.profile) && replay.menus == batch.menus);
    cout << "Winters units=" << batch.units << " completed=2000 decisions=" << answers
         << " reached dialogue=" << pages << " menus=" << menus.size()
         << " states=" << initial.states << "/" << replay.states << " options=" << initial.choices
         << "/" << replay.choices << " gallery returns=" << replay.verifiedChapters << endl;
    if (batch.units == 99)
        voices(p, path);
    assert(!p.prepare() && p.error.find("图像") != string::npos);
}
int main(int argc, char **argv) {
    assert(argc == 4);
    test(argv[1], {104, 21801, 49, 106, 13229, 103, 13529, 11566});
    test(argv[2], {99, 31898, 62, 133, 18527, 98, 16090, 14409});
    test(argv[3], {72, 16723, 103, 187, 9892, 71, 45822, 9667});
    cout << "PASS Winters control flow and original update validation" << endl;
}
