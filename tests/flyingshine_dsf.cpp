// Check local DSF subroutines without embedding any third-party game data.
// Arguments: script path, number of pages before CSQ, number of answers (0 if none).
#include "formats.hpp"
#include "../plugins/flyingshine/src/machine.hpp"
#include <cassert>
#include <iostream>
int main(int argc, char **argv) {
    using namespace flyingshine;
    assert(argc >= 4 && argc % 3 == 1);
    for (int i = 1; i < argc; i += 3) {
        auto pages = std::stoul(argv[i + 1]), arity = std::stoul(argv[i + 2]);
        Program p;
        p.files.emplace("start.dsf", Entry{argv[i], 0, u32(fileSize(argv[i]))});
        assert(p.parse());
        if (!arity)
            assert(Player::validate(p));
        for (unsigned j = 0; j < (arity ? arity : 1); ++j) {
            Player vm;
            assert(vm.restore(p, {}, Bookmark{u32(pages + (arity ? 1 : 0))}));
            assert(vm.choices.size() == arity);
            assert(!vm.step(arity ? int(j) : -1) && vm.ended);
            if (arity)
                assert(vm.vars.at("$b") == int(j + 1));
        }
        std::cout << "PASS DSF pages=" << pages << " answers=" << arity << "\n";
    }
}
