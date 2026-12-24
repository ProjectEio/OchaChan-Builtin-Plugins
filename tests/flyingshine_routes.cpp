// Partial interoperability test: compile the route controllers and check the
// next requested chapter. Absent chapters must not resolve to instruction 0.
#include "formats.hpp"
#include "../plugins/flyingshine/src/machine.hpp"
#include <cassert>
#include <iostream>
int main(int argc, char **argv) {
    using namespace flyingshine;
    assert(argc == 2);
    Program p;
    for (auto filename : {"global.def", "system.def", "player.def", "cca.dsf", "ccb.dsf", "ccc.dsf",
                          "CCC0006c.dsf", "CCC0006d.dsf", "CCC0010a.dsf"}) {
        auto full = string(argv[1]) + "/" + filename;
        assert(fileSize(full) > 0);
        p.files.emplace(lower(filename), Entry{full, 0, u32(fileSize(full))});
    }
    assert(p.definitions());
    for (auto stem : {"cca", "ccb", "ccc", "ccc0006c", "ccc0006d", "ccc0010a"}) {
        assert(p.linkFile(stem) && p.compile(string(stem) + ".dsf"));
    }
    assert(!p.resolve());
    assert(p.offsets.at("ccc0006c.dsf") == 525);
    assert(count_if(p.code.begin(), p.code.end(),
                    [](auto &op) { return op.op == Op::Conditional; }) == 96);
    auto check = [&](string selector, vector<string> destinations) {
        auto it = find_if(p.code.begin() + p.offsets.at("ccc.dsf"), p.code.end(),
                          [&](auto &op) { return op.op == Op::Call && op.name == selector; });
        assert(it != p.code.end());
        Player state;
        state.begin(p);
        state.pc = size_t(it - p.code.begin());
        assert(state.step() && state.choices.size() == destinations.size());
        for (size_t i = 0; i < destinations.size(); ++i) {
            auto vm = state;
            assert(!vm.step(int(i)) && !vm.ended);
            assert(vm.calls.empty() && vm.pc > 0 && vm.pc <= p.code.size());
            const auto &next = p.code[vm.pc - 1];
            assert(next.op == Op::Call && next.name == destinations[i] && next.target == SIZE_MAX);
        }
    };
    check("ccc0006c.dsf", {"ccc0007.dsf", "ccb0003.dsf"});
    check("ccc0006d.dsf", {"ccc0007.dsf", "ccb0003.dsf", "ccc0009.dsf"});
    check("ccc0010a.dsf", {"ccc0011a.dsf", "ccc0011b.dsf"});
    std::cout << "PASS DSF 3 controllers, 96 conditions and 7 requested chapters\n";
}
