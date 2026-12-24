// Exercise exported functions in an ISM data archive. No game text is emitted.
#include "formats.hpp"
#include "../plugins/ism/src/playback.hpp"
#include <cassert>
#include <iostream>
int main(int argc, char **argv) {
    using namespace ism;
    assert(argc == 2);
    Program p;
    ocha::pack::MountedPack arc;
    assert(ocha::pack::mountArchive<ocha::pack::mountIsmIsa>(argv[1], arc));
    for (auto &file : arc.entries) {
        string key = resourceName(utf8(file.name));
        if (!key.ends_with(".ism"))
            continue;
        Entry item{argv[1], u32(file.offset), u32(file.size)};
        assert(p.add(key, item.read()));
    }
    assert(p.link());
    Player boot;
    assert(boot.start(p));
    bool starts = boot.step();
    cout << "startup=" << starts << " location=" << boot.origin->name << "+" << boot.address
         << " startup_ops=" << boot.cycles << " layers=" << boot.layers.size() << endl;
    assert(starts || !boot.issue.empty());
    Player vm;
    unsigned waits = 0;
    vm.program = &p;
    for (auto &[name, unit] : p.modules)
        vm.enable(unit);
    auto execute = [&](string name, vector<Value> args) -> Value {
        for (auto &[key, unit] : p.modules) {
            if (!unit.exports.contains(name))
                continue;
            vm.done = false;
            vm.stack = std::move(args);
            assert(vm.enter(unit, unit.exports.at(name)));
            while (!vm.done) {
                auto op = vm.nextOp();
                if (!op || !vm.execute(*op)) {
                    cerr << name << " at " << vm.origin->name << "+" << vm.address
                         << " op=" << (op ? int(op->kind) : -1) << " stack=" << vm.stack.size()
                         << " " << vm.issue << endl;
                    abort();
                }
                if (!vm.done && vm.wake > vm.ticks) {
                    vm.ticks = vm.wake;
                    ++waits;
                }
            }
            assert(vm.stack.empty() && vm.calls.empty());
            return vm.result;
        }
        cerr << "Absent export " << name << endl;
        abort();
    };
    for (int i : {0, 7, 81, 4096}) {
        execute("SysFlag_SetFlag%2", {int32_t(i), int32_t(100 + i)});
        assert(get<int32_t>(execute("SysFlag_RefFlag%1", {int32_t(i)})) == 100 + i);
        execute("SysFlag_SetSystemFlag%2", {int32_t(i), int32_t(500 - i)});
        assert(get<int32_t>(execute("SysFlag_RefSystemFlag%1", {int32_t(i)})) == 500 - i);
        assert(get<int32_t>(execute("SysFlag_RefFlag%1", {int32_t(i)})) == 100 + i);
    }
    execute("SysFlag_SetFlag%2", {int32_t(45), string("Slate")});
    assert(get<string>(execute("SysFlag_RefFlag%1", {int32_t(45)})) == "Slate");
    execute("InitializeGameFlag%0", {});
    assert(get<int32_t>(execute("SysFlag_RefFlag%1", {int32_t(4096)})) == 0);
    vm.input.button = 1;
    assert(get<int32_t>(execute("SysLib_CheckLClick%0", {})) == 1);
    assert(get<int32_t>(execute("SysLib_CheckLClick%0", {})) == 0);
    vm.input.button = 0;
    assert(get<int32_t>(execute("SysLib_CheckLClick%0", {})) == 0);
    vm.input.key = 32;
    assert(get<int32_t>(execute("SysLib_CheckKeyPress%1", {int32_t(32)})) == 1);
    assert(get<int32_t>(execute("SysLib_CheckKeyPress%1", {int32_t(32)})) == 0);
    vm.input.key = 0;
    vm.text = "Discard";
    execute("Main_ClearText%0", {});
    assert(vm.text.empty());
    execute("Main_MoveBackgroundPassWait%4", {int32_t(-86), int32_t(22), int32_t(0), int32_t(350)});
    auto &plane = vm.layers.at(28);
    assert(plane.x.at(vm.ticks) == 0 && plane.x.at(vm.ticks + 175) == -43 &&
           plane.y.at(vm.ticks + 350) == 22);
    auto t = vm.ticks;
    execute("Main_ShakeScreen%3", {int32_t(3), int32_t(5), int32_t(0)});
    assert(vm.ticks == t + 600 && waits == 6 && vm.layers.at(128).x.at(vm.ticks) == 0);
    cout << "waits=" << waits << " duration=" << vm.ticks << "ms " << flush;
    cout << "PASS boot=" << p.entry << " function=" << p.modules.at(p.entry).boot
         << " ops=" << vm.cycles << " flags=" << vm.flags.size() << endl;
}
