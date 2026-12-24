#include "formats.hpp"
#include "../plugins/ism/src/package.hpp"
#include "../plugins/ism/src/module.hpp"
#include <cassert>
#include <iostream>
int main(int argc, char **argv) {
    using namespace ism;
    assert(argc > 1);
    for (int i = 1; i < argc; ++i) {
        ocha::pack::MountedPack archive;
        assert(ocha::pack::mountArchive<ocha::pack::mountIsmIsa>(argv[i], archive));
        size_t modules = 0, invalid = 0, ops = 0, functions = 0, links = 0, branches = 0, boot = 0;
        for (auto &f : archive.entries) {
            if (!lower(f.name).ends_with(".ism"))
                continue;
            Entry entry{argv[i], u32(f.offset), u32(f.size)};
            Module m;
            ++modules;
            if (!m.parse(entry.read())) {
                if (++invalid < 5)
                    cerr << "invalid unit=" << modules << " after=" << m.ops.size()
                         << " offset=" << (m.ops.empty() ? 0 : m.ops.back().offset) << endl;
                continue;
            }
            if (m.boot != Module::none)
                ++boot;
            ops += m.ops.size();
            functions += m.functions.size();
            links += m.imports.size();
            branches += m.branches.size();
        }
        cout << "modules=" << modules << " invalid=" << invalid << " functions=" << functions
             << " ops=" << ops << " imports=" << links << " switches=" << branches
             << " boot=" << boot << endl;
        assert(!invalid && modules && boot == 1);
    }
}
