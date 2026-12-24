// Original early CD and extensionless scene sets. Emit only numeric totals.
#include "formats.hpp"
#include "../plugins/xuse/src/game.hpp"
#include <iostream>
#include <cassert>
#include <filesystem>
namespace fs = std::filesystem;
int main(int argc, char **argv) {
    using namespace xuse;
    assert(argc == 3);
    for (int i = 1; i < argc; ++i) {
        Library p;
        size_t text = 0, jumps = 0, menus = 0, labels = 0, ops = 0, targets = 0, voiced = 0,
               empty = 0, absent = 0, links = 0, visited = 0;
        auto root = fs::path(argv[i]);
        for (auto &item : fs::directory_iterator(root)) {
            if (!item.is_regular_file())
                continue;
            auto path = item.path().string();
            auto raw = Entry{path, 0, u32(fileSize(path))}.read();
            assert(Episode::layout(raw));
            if (!p.addEpisode(item.path().stem().string(), raw, i == 1)) {
                cerr << p.problem << endl;
                abort();
            }
        }
        assert(p.sequence());
        auto banks = root.parent_path().parent_path() / "CD";
        for (auto &file : fs::directory_iterator(banks)) {
            auto name = lower(file.path().filename().string());
            if (name.starts_with("bv"))
                assert(p.audio.mount(p, name, file.path().string()));
        }
        Player vm;
        vm.game = &p;
        for (auto &[id, e] : p.episodes) {
            menus += e.menus.size();
            labels += e.labels.size();
            ops += e.code.size();
            for (auto &op : e.code)
                jumps += op.op >= 0x31 && op.op <= 0x42;
            for (auto &[pc, options] : e.menus) {
                assert(vm.enter(id));
                vm.line = pc;
                assert(vm.advance() && vm.choices.size() == options.size());
                for (size_t j = 0; j < options.size(); ++j) {
                    assert(vm.choices[j].label == options[j]);
                    vm.selection = vm.choices[j].result;
                    vm.line = pc + 1;
                    auto n = vm.line;
                    while (vm.line < e.code.size() && e.code[vm.line].op == 0x32 &&
                           vm.line < n + 16) {
                        auto &r = e.code[vm.line];
                        auto next = r.hi() == vm.selection ? e.labels[r.mode] : vm.line + 1;
                        assert(vm.record() && vm.line == next);
                        ++links;
                        if (r.hi() == vm.selection)
                            break;
                    }
                    ++targets;
                }
                vm.choices.clear();
            }
            for (auto &[pc, page] : e.pages) {
                ++text;
                if (e.voices.contains(pc) && !p.audio.find("bv", e.voices.at(pc)))
                    continue;
                assert(vm.enter(id));
                vm.line = pc;
                assert(vm.advance() && vm.text == page);
                ++visited;
            }
            for (auto &[pc, index] : e.voices) {
                auto key = p.audio.find("bv", index);
                if (!key) {
                    ++absent;
                    continue;
                }
                if (key->empty()) {
                    ++empty;
                    continue;
                }
                assert(vm.enter(id));
                vm.line = pc;
                assert(vm.record() && vm.scene.voice == *key);
                auto clip = p.find(*key + ".ogg");
                assert(clip && clip->size >= 27);
                ++voiced;
            }
            for (u32 k = 0; k < e.code.size(); ++k) {
                auto &r = e.code[k];
                if (r.op != 0x3c && !(i == 1 && r.op == 0x55))
                    continue;
                assert(vm.enter(id));
                vm.line = k;
                assert(vm.record());
                assert(vm.part->number == (r.op == 0x3c ? r.mode : r.value) && !vm.line);
                if (r.op == 0x55) {
                    assert(vm.returns.size() == 1 && vm.returns[0].first == &e &&
                           vm.returns[0].second == k + 1);
                    vm.returns.clear();
                }
            }
        }
        if (i == 1) {
            const auto hd = root.parent_path();
            assert(p.audio.mount(p, "k0000", (hd / "k0000").string()));
            // These files stay in the original installation. The test uses
            // only the bank directory and stream identifiers, never the mixer.
            bool full = fs::is_regular_file(hd / "BM0000.xs2");
            if (full) {
                assert(p.audio.mount(p, "bm0000.xs2", (hd / "BM0000.xs2").string()));
                auto type = Entry{(hd / "bg0000.gaf").string(), 0, 4}.read();
                assert(type.size() == 4 && !memcmp(type.data(), "GAF4", 4));
                p.pictures.unavailable.insert("bg");
            }
            Player run;
            assert(run.restore(p, {}, Bookmark{1}) && run.timer == 1000);
            assert(run.step() && !run.text.empty());
            assert(run.step() && run.choices.size() == 2);
            auto pos = run.mark;
            for (int k = 0; k < 2; ++k) {
                Player pick;
                assert(pick.restore(p, {}, pos) && pick.step(k));
                auto stopped = [&](Player &q) {
                    assert(!q.step() && q.scene.effect == "k29");
                    if (full)
                        assert(q.scene.music == "bm2" && q.issue.find("CD 1+24") != string::npos &&
                               q.issue.find("GAF4") != string::npos && q.issue.ends_with("bg73"));
                    else
                        assert(q.issue.find("CD 1+16") != string::npos && q.issue.ends_with("bm2"));
                };
                if (k == 0) {
                    assert(pick.timer == 1000 && pick.choices.empty());
                    stopped(pick);
                } else {
                    assert(pick.choices.size() == 2 && pick.globals.at(92) == 1);
                    Player saved;
                    assert(saved.restore(p, {}, pick.mark));
                    assert(saved.line == pick.line && saved.globals == pick.globals &&
                           saved.choices.size() == 2);
                    assert(saved.step(1) && saved.timer == 1000);
                    stopped(saved);
                    assert(!pick.step(0) && pick.issue == saved.issue);
                }
            }
            cout << "opening choices=4 stops=3 at " << (full ? "GAF4.bg73" : "missing.bm2") << endl;
        }
        cout << "scenes=" << p.episodes.size() << " labels=" << labels << " cmds=" << ops
             << " messages=" << text << " visited=" << visited << " menus=" << menus
             << " items=" << targets << " branches=" << links << " jumps=" << jumps
             << " voice=" << voiced << " empty=" << empty << " absent=" << absent << endl;
    }
}