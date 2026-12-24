// Optional interoperability check on a local HGO module without copying game data.
// Arguments: HGO file followed by selector function name / expected arm count pairs.
#include "formats.hpp"
#include "../plugins/activesoft/src/machine.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
int main(int argc, char **argv) {
    using namespace activesoft;
    assert(argc >= 4 && argc % 2 == 0);
    std::ifstream input(argv[1], std::ios::binary);
    assert(input);
    Bytes data(std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{});
    for (int i = 2; i < argc; i += 2) {
        Program program;
        assert(program.parse(data, argv[i]));
        int n = std::stoi(argv[i + 1]);
        for (int j = 0; j < n; ++j) {
            Player player;
            assert(player.restore(program, {}, Bookmark{1}));
            assert(player.choices.size() == size_t(n));
            assert(!player.step(j) && player.ended);
            assert(player.value == j + 1);
        }
        std::cout << "PASS " << argv[i] << " returned " << n << " distinct selector values\n";
    }
}
