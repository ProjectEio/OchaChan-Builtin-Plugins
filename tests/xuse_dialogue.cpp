// Exercise dialogue opcodes in place. Tests do not synthesize or replace
// unprovided media. Counts include explicit rejections for missing banks.
#include "formats.hpp"
#include "../plugins/xuse/src/presentation.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
namespace fs = std::filesystem;
int main(int argc, char **argv) {
    using namespace xuse;
    assert(argc > 1);
    size_t pages = 0, speech = 0, denied = 0, notes = 0, waits = 0, shakes = 0;
    for (int arg = 1; arg < argc; ++arg) {
        Library p;
        auto folder = fs::path(argv[arg]).parent_path().parent_path() / "CD";
        if (fs::is_directory(folder)) {
            for (const auto &f : fs::directory_iterator(folder)) {
                auto key = lower(f.path().filename().string());
                if (key.starts_with("bv"))
                    assert(p.audio.mount(p, key, f.path().string()));
            }
        }
        ocha::pack::MountedPack arc;
        assert(ocha::pack::mountArchive<ocha::pack::mountXuseXarc>(argv[arg], arc));
        for (auto &file : arc.entries) {
            auto raw = Entry{argv[arg], u32(file.offset), u32(file.size)}.read();
            if (raw.size() >= 4 && !memcmp(raw.data(), "VAR\0", 4))
                continue;
            assert(p.add(file.name, raw));
        }
        for (auto &[name, unit] : p.modules) {
            for (auto &[pc, line] : unit.lines) {
                Presentation vm;
                assert(vm.begin(p, unit, pc));
                if (line.spoken && p.audio.records.empty()) {
                    assert(!vm.play() && !vm.issue.empty() && !vm.ended);
                    ++denied;
                    continue;
                }
                if (!vm.play()) {
                    cerr << "dialogue " << name << " " << pc << " " << vm.issue << endl;
                    abort();
                }
                assert(vm.frame.pc == unit.next[pc] && vm.text == line.text && !vm.text.empty());
                ++pages;
                if (line.spoken) {
                    ++speech;
                    auto entry = p.find(vm.scene.voice + ".ogg");
                    u8 header[4];
                    assert(entry && entry->size >= 27 &&
                           ocha::runtime::readFileAt(entry->path.c_str(), entry->offset, header,
                                                     4) == 4 &&
                           !memcmp(header, "OggS", 4));
                }
                notes += vm.notes.size();
            }
            for (u32 pc = 0; pc < unit.rows.size(); pc = unit.next[pc]) {
                auto op = unit.rows[pc].kind;
                if (op == 0x66 || op == 0x7e || op == 0x6c) {
                    Presentation vm;
                    assert(vm.begin(p, unit, pc));
                    auto cmd = vm.next();
                    assert(cmd && vm.present(*cmd));
                    if (op == 0x6c) {
                        assert(vm.scene.shakeMs >= 0);
                        ++shakes;
                    } else {
                        assert(vm.timer > 0);
                        ++waits;
                    }
                }
            }
        }
    }
    cout << "PASS original dialogue=" << pages << " voices=" << speech << " missing bank=" << denied
         << " notes=" << notes << " waits=" << waits << " shakes=" << shakes << endl;
    assert(pages > 0);
}
