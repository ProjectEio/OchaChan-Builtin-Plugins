// Execute original typed exports, independently of the full startup scene.
#include "formats.hpp"
#include "../plugins/xuse/src/machine.hpp"
#include <cassert>
#include <iostream>
namespace {
using namespace xuse;
void load(Library &p, const char *path) {
    ocha::pack::MountedPack archive;
    assert(ocha::pack::mountArchive<ocha::pack::mountXuseXarc>(path, archive));
    for (auto &file : archive.entries) {
        auto bytes = Entry{path, u32(file.offset), u32(file.size)}.read();
        if (bytes.size() >= 4 && !memcmp(bytes.data(), "VAR\0", 4))
            continue;
        assert(p.add(file.name, bytes));
    }
}
void run(Machine &m, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        auto r = m.next();
        if (!r || !m.command(*r)) {
            cerr << "row=" << m.at << " op=" << (r ? int(r->kind) : -1) << " " << m.issue << endl;
            abort();
        }
    }
}
} // namespace
int main(int argc, char **argv) {
    assert(argc == 4);
    Library smk;
    load(smk, argv[1]);
    auto &common = smk.modules.at("1");
    Machine init;
    assert(init.begin(smk, common, common.locations[0].at("init")));
    run(init, 3);
    assert(init.ended && init.left == 64 && init.top == 456 && !init.caption.empty());
    Machine boot;
    auto &opening = smk.modules.at("0");
    assert(boot.begin(smk, opening, opening.locations[0].at("start")));
    run(boot, 2);
    assert(boot.globals.at(32853) == 1 && boot.globals.at(32852) == 0);
    // Invoke a local routine which dispatches to a second local routine with
    // two forwarded parameters and a literal. All three slots are observable.
    Machine nested;
    assert(nested.begin(smk, common, 7, {47, 65}));
    run(nested, 1);
    assert(nested.calls.size() == 1 && nested.frame.pc == 16);
    assert(nested.frame.locals == vector<int>({47, 65, 800}));
    assert(nested.calls[0].pc == 14);
    Library second;
    load(second, argv[2]);
    auto &arithmetic = second.modules.at("0");
    unsigned cases = 0;
    for (int i = 1; i <= 256; ++i) {
        Machine m;
        assert(m.begin(second, arithmetic, 182, {i}));
        run(m, 4);
        assert(!m.window && m.frame.locals.at(0) == (i - 1) * 2 + 5121);
        ++cases;
    }
    auto &branch = second.modules.at("1");
    for (int i = 0; i < 2; ++i) {
        Machine m;
        assert(m.begin(second, branch, 23));
        m.globals[32774] = i;
        run(m, 1);
        assert((m.frame.pc == 28) == (i != 0));
    }
    Library nori;
    load(nori, argv[3]);
    Machine route;
    assert(route.begin(nori, nori.modules.at("10"), 0));
    run(route, 8);
    assert(route.frame.pc == 31 && route.globals.at(32780) == 0 && !route.checkpoint.empty());
    cout << "PASS SMK init, nested calls, arithmetic=" << cases
         << " branches=2 NORI steps=" << route.steps << endl;
}
