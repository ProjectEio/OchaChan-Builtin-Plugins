// Validate the original archive, symbol tables, dialogue records and addresses.
#include "formats.hpp"
#include "../plugins/xuse/src/smk.hpp"
#include <cassert>
#include <iostream>
#include <set>

int main(int argc, char **argv) {
    using namespace xuse;
    assert(argc > 1);
    size_t invalid = 0;
    for (int arg = 1; arg < argc; ++arg) {
        ocha::pack::MountedPack pack;
        assert(ocha::pack::mountArchive<ocha::pack::mountXuseXarc>(argv[arg], pack));
        size_t commands = 0, count = 0, rows = 0, symbols = 0, lines = 0, spoken = 0, notes = 0;
        set<u32> voices;
        map<string, int> errors;
        for (auto &item : pack.entries) {
            auto b = Entry{argv[arg], u32(item.offset), u32(item.size)}.read();
            if (b.size() >= 4 && !memcmp(b.data(), "VAR\0", 4))
                continue;
            Unit unit;
            if (!unit.parse(b)) {
                if (++errors[unit.error] <= 1 && errors.size() <= 4)
                    cerr << item.name << " " << unit.error << endl;
                ++invalid;
                continue;
            }
            rows += unit.rows.size();
            commands += unit.operations;
            for (auto &tab : unit.tables)
                symbols += tab.size();
            ++count;
            for (auto &[pc, line] : unit.lines) {
                assert(!line.text.empty());
                ++lines;
                if (line.spoken) {
                    ++spoken;
                    if (line.voice)
                        voices.insert(line.voice % 100000);
                }
                notes += line.notes.size();
            }
        }
        cout << "units=" << count << " instructions=" << rows << " commands=" << commands
             << " symbols=" << symbols << " dialogue=" << lines << " voiced=" << spoken
             << " voice_ids=" << voices.size() << " notes=" << notes << endl;
    }
    cout << "invalid=" << invalid << endl;
    return invalid != 0;
}
