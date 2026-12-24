// Read a standalone ZMOA locally. This test prints totals and no script data.
#include "formats.hpp"
#include "../plugins/giga/src/scenario.hpp"
#include <cassert>
#include <iostream>
int main(int argc, char **argv) {
    using namespace giga;
    assert(argc == 2 || (argc == 3 && string_view(argv[2]) == "--exercitus"));
    auto n = fileSize(argv[1]);
    assert(n && n <= 32u << 20);
    auto input = Entry{argv[1], 0, u32(n)}.read();
    Script p;
    if (!p.parse(input)) {
        cerr << p.issue << endl;
        return 1;
    }
    size_t rows = 0, tokens = 0, local = 0, defs = 0, calls = 0, text = 0;
    size_t links = 0, tests = 0, choices = 0, metas = 0, blocks = 0, portraits = 0;
    for (auto &[index, menu] : p.menus) {
        assert(p.code[index].action == Action::Menu);
        for (auto pc : menu.destinations)
            assert(p.code.at(pc).action == Action::Label);
        choices += menu.captions.size();
    }
    for (auto &line : p.code) {
        switch (line.action) {
        case Action::If:
            ++tests;
            break;
        case Action::Text:
            ++blocks;
            break;
        case Action::Stand:
            ++portraits;
            break;
        case Action::Go:
        case Action::GoIf:
        case Action::Call:
        case Action::CallIf:
            assert(p.code.at(line.target).action == Action::Label);
            ++links;
            break;
        case Action::Extension:
            ++metas;
            break;
        default:
            break;
        }
    }
    for (auto &file : p.sources) {
        rows += file.rows.size();
        local += file.labels.size();
        for (auto &line : file.rows) {
            tokens += line.size();
            for (auto &v : line) {
                if (v.kind == Body)
                    ++text;
                if (v.kind == Call) {
                    assert(!p.function(v).empty());
                    ++calls;
                }
            }
        }
    }
    for (auto &[id, v] : p.functions)
        defs += v.size();
    cout << "files=" << p.sources.size() << " rows=" << rows << " tokens=" << tokens
         << " globals=" << p.labels.size() << " local=" << local
         << " variables=" << p.variables.size() << " functions=" << defs << " calls=" << calls
         << " body=" << text << endl;
    cout << "links=" << links << " tests=" << tests << " menus=" << p.menus.size()
         << " choices=" << choices << " dialogue=" << blocks << " layered=" << portraits
         << " external=" << metas << endl;
    assert(p.code.size() == rows && p.start != absent);
    Player vm;
    assert(vm.begin(p, p.start));
    bool shown = vm.step();
    cout << "initial steps=" << vm.steps << " return depth=" << vm.stack.size()
         << " stopped=" << !shown << " complete=" << vm.ended << " reason=" << p.failure << endl;

    if (argc != 3)
        return 0;
    // Optional unmodified public bytecode sample without related maps, cards or media.
    assert(p.sources.size() == 240 && rows == 227784 && tokens == 533011 && calls == 99627);
    assert(links == 641 && tests == 348 && choices == 21 && blocks == 31211 && portraits == 8522);
    assert(vm.steps == 79 && vm.stack.size() == 1 && vm.members.size() == 3 && !shown && !vm.ended);
    assert(p.failure.find("egs_init.txt+8") != string::npos &&
           p.failure.find("egs_buildplayerdeck") != string::npos);
    p.failure.clear();
    size_t picked = 0, frames = 0, spoken = 0, groups = 0, ifBlocks = 0, conditionalCalls = 0;
    size_t partyOps = 0, progressOps = 0, notices = 0;
    Player state;
    assert(state.begin(p, p.start));
    // First supply the member declarations referenced by skill changes.
    for (u32 i = 0; i < p.code.size(); ++i) {
        auto &cmd = p.code[i];
        auto row = p.tokens(cmd);
        if (cmd.action == Action::Party && p.function(row[1]) == "egs_addmember") {
            assert(state.instruction(i));
            ++partyOps;
        }
    }
    for (u32 i = 0; i < p.code.size(); ++i) {
        auto &cmd = p.code[i];
        if (cmd.action == Action::Party && p.function(p.tokens(cmd)[1]) != "egs_addmember") {
            if (!state.instruction(i)) {
                cerr << "member unavailable " << i << endl;
                return 1;
            }
            ++partyOps;
        }
        if (cmd.action == Action::Progress) {
            if (!state.instruction(i)) {
                cerr << "unresolved progress " << i << endl;
                return 1;
            }
            ++progressOps;
        }
        if (cmd.action == Action::Notice) {
            Player message;
            assert(message.begin(p, i) && message.step() && !message.text.empty());
            ++notices;
        }
    }
    cout << "party=" << partyOps << " progress=" << progressOps << " notices=" << notices
         << " members=" << state.members.size() << " money=" << state.money << endl;
    assert(notices == 164 && state.money == 4000 && partyOps + progressOps + notices == 499);
    for (auto &[index, m] : p.menus) {
        Player menu;
        assert(menu.begin(p, index - 1));
        assert(menu.step() && menu.choices.size() == m.destinations.size());
        for (size_t i = 0; i < m.destinations.size(); ++i) {
            auto branch = menu;
            assert(branch.choices[i].label == m.captions[i] && branch.answer(int(i)));
            assert(branch.pc == m.destinations[i] && branch.mark.count == 1);
            ++picked;
        }
    }
    // Each isolated call starts with new state. Never suppress a voice request or
    // replace a publisher image. Exercise only self-contained dialogue blocks.
    Player base;
    assert(base.begin(p, p.start));
    for (u32 i = 0; i < p.code.size(); ++i) {
        auto &cmd = p.code[i];
        if (cmd.action == Action::Text) {
            Arguments a;
            assert(callArguments(p.tokens(cmd), a));
            if (a.size() >= 2) {
                ++spoken;
                continue;
            }
            Player item = base;
            item.pc = i;
            while (p.code.at(item.pc).action != Action::EndText) {
                assert(item.step() && !item.text.empty() && item.scene.voice.empty());
                ++frames;
                while (item.pc != absent && p.code.at(item.pc).action == Action::Empty)
                    ++item.pc;
            }
            assert(item.instruction(item.pc) && item.speaker.empty());
            ++groups;
        } else if (cmd.action == Action::If) {
            auto t = p.tokens(cmd);
            if (any_of(t.begin(), t.end(), [&](auto &v) {
                    return v.kind == Call && p.function(v) != "getreplaymode" &&
                           p.function(v) != "getdialogresult";
                }))
                continue;
            Player item = base;
            assert(item.instruction(i) && (item.pc == cmd.next || item.pc == cmd.target));
            ++ifBlocks;
        } else if (cmd.action == Action::CallIf || cmd.action == Action::GoIf ||
                   cmd.action == Action::Go || cmd.action == Action::Call) {
            Player item = base;
            assert(item.instruction(i) && (item.pc == cmd.next || item.pc == cmd.target));
            if (cmd.action == Action::Call)
                assert(item.stack.size() == 1 && item.stack.front() == cmd.next);
            ++conditionalCalls;
        }
    }
    cout << "unvoiced=" << groups << " pages=" << frames << " voiced=" << spoken
         << " if=" << ifBlocks << " transfers=" << conditionalCalls << " selected=" << picked
         << endl;
    assert(groups + spoken == blocks && frames >= groups && conditionalCalls == links &&
           picked == choices && ifBlocks > 200 && p.failure.empty());
}
