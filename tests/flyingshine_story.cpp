// Control flow regression against the unmodified public DSF source tree.
// No pictures, sounds or movie frames are supplied to this test. Runtime
// validation separately requires the actual media before a game can open.
#include "formats.hpp"
#include "../plugins/flyingshine/src/progress.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
using namespace flyingshine;
namespace fs = std::filesystem;

static void source(Program &p, const fs::path &root) {
    vector<string> scripts;
    Compiler check;
    for (auto &f : fs::directory_iterator(root)) {
        if (!f.is_regular_file())
            continue;
        auto name = lower(f.path().filename().string());
        auto full = f.path().string();
        if (!name.ends_with(".dsf") && !name.ends_with(".def"))
            continue;
        assert(p.files.emplace(name, Entry{full, 0, u32(f.file_size())}).second);
        if (name.ends_with(".dsf"))
            scripts.push_back(name);
    }
    check.files = p.files;
    assert(check.definitions());
    sort(scripts.begin(), scripts.end());
    for (auto &name : scripts) {
        assert(check.linkFile(name.substr(0, name.size() - 4)));
        assert(check.compile(name));
    }
    assert(scripts.size() == 294 && check.code.size() == 117625);
    assert(p.link() && p.title && p.story);
    assert(p.scripts.size() == 289 && p.variables.size() == 210 && p.globals.size() == 167);
    assert(p.code.size() == 116955);
    cout << "DSF files=" << scripts.size() << " linked=" << p.scripts.size()
         << " instructions=" << p.code.size() << endl;
}
static void compare(const Player &v) {
    Player save;
    Storage disk;
    disk.fingerprint = v.program->fingerprint;
    disk.update(*v.program);
    if (v.opening)
        assert(save.restore(*v.program, {}, v.mark));
    else {
        disk.latest = disk.quick = disk.slots[2] = v.mark;
        auto bytes = disk.pack();
        Storage parsed;
        assert(parsed.parse(bytes, disk.fingerprint));
        assert(parsed.latest.answers == v.mark.answers && parsed.latest.initial == v.mark.initial);
        assert(parsed.quick.answers == parsed.latest.answers &&
               parsed.slots[2].page == v.mark.page);
        assert(save.restore(*v.program, {}, parsed.latest));
        assert(!Storage{}.parse(bytes, disk.fingerprint + 1));
        bytes[17] ^= 1;
        assert(!Storage{}.parse(bytes, disk.fingerprint));
        bytes.pop_back();
        assert(!Storage{}.parse(bytes, disk.fingerprint));
    }
    assert(save.pc == v.pc && save.at == v.at && save.calls == v.calls && save.vars == v.vars);
    assert(save.timer == v.timer && save.mark.answers == v.mark.answers && save.text == v.text &&
           save.buffer == v.buffer);
    assert(save.window == v.window && save.fontSize == v.fontSize && save.mode == v.mode &&
           save.box == v.box);
    assert(save.movie == v.movie && save.choices.size() == v.choices.size());
    assert(save.scene.sprites.size() == v.scene.sprites.size() &&
           save.scene.duration() == v.scene.duration());
    for (auto &[id, s] : v.scene.sprites) {
        auto &t = save.scene.sprites.at(id);
        assert(t.file == s.file && t.x == s.x && t.y == s.y);
    }
    for (size_t i = 0; i < v.choices.size(); ++i)
        assert(save.choices[i].label == v.choices[i].label);
}
static void intro(Program &p) {
    Player vm;
    vm.begin(p, true);
    unsigned movies = 0;
    while (vm.step()) {
        if (!vm.movie.empty())
            ++movies;
        compare(vm);
    }
    assert(vm.title && vm.ended && movies == 1 && vm.mark.page == 3);
    assert(vm.error.empty());
}

static void play(Program &p, const Routes &g, int seed) {
    Player vm;
    vm.begin(p);
    unsigned u = unsigned(seed);
    int answer = -1;
    size_t lines = 0, frames = 0, reloads = 0, films = 0;
    auto node = g.graph.front().dest.at(0);
    while (vm.step(answer)) {
        answer = -1;
        if (vm.timer)
            ++frames;
        else if (!vm.movie.empty())
            ++films;
        else if (vm.choices.empty())
            ++lines;
        else {
            if (seed >= 0) {
                u = u * 1664525u + 1013904223u;
                answer = int((u >> 8) % vm.choices.size());
            } else {
                auto &v = g.graph.at(node);
                assert(vm.choices.size() == v.dest.size());
                for (unsigned i = 0; i < v.dest.size(); ++i) {
                    unsigned next = v.dest[i];
                    if (next == UINT32_MAX || g.graph.at(next).distance + 1 == v.distance) {
                        answer = int(i);
                        node = next;
                        break;
                    }
                }
                assert(answer >= 0);
            }
        }
        if ((seed < 0 && (vm.mark.page == 1 || vm.mark.page % 13571 == 0 ||
                          (!vm.choices.empty() && vm.mark.answers.size() % 9 == 0))) ||
            (seed == 1 && !vm.choices.empty() && vm.mark.answers.size() == 265)) {
            compare(vm);
            ++reloads;
        }
    }
    assert(vm.title && vm.ended && vm.error.empty());
    if (seed < 0) {
        assert(node == UINT32_MAX);
        assert(vm.mark.answers.size() + 1 == g.graph.front().distance);
    }
    cout << "DSF choices=" << vm.mark.answers.size() << " dialogue=" << lines
         << " animations=" << frames << " movies=" << films << " restores=" << reloads << endl;
    if (seed == -1)
        assert(vm.sync(p));
}
static void report(const Routes &g) {
    cout << "DSF decisions=" << g.inputs << " states=" << g.graph.size()
         << " exit states=" << g.reachable << " menus=" << g.menus << " dialogue=" << g.lines
         << " timers=" << g.animations << " movies=" << g.films << " steps=" << g.steps
         << " shortest=" << g.graph[0].distance - 1 << endl;
}
int main(int argc, char **argv) {
    assert(argc == 2);
    Program p;
    source(p, argv[1]);
    intro(p);
    Routes cold;
    bool valid = cold.inspect(p);
    if (!valid)
        cerr << cold.error << endl;
    assert(valid);
    report(cold);
    for (int i = 0; i < 4; ++i)
        play(p, cold, i);
    play(p, cold, -1);
    Storage saved;
    saved.fingerprint = p.fingerprint;
    saved.update(p);
    auto state = saved.pack();
    for (auto &name : p.globals)
        p.profile.at(name) = p.variables.at(name);
    Storage reloaded;
    assert(reloaded.parse(state, p.fingerprint) && reloaded.install(p));
    Routes replay;
    valid = replay.inspect(p);
    if (!valid)
        cerr << replay.error << endl;
    report(replay);
    assert(valid);
    play(p, replay, -2);
    size_t menu = 0, text = 0, all = 0;
    for (size_t i = 0; i < p.code.size(); ++i) {
        bool choice = p.code[i].op == Op::Choice;
        all += choice;
        if (!cold.seen[i] && !replay.seen[i]) {
            if (p.code[i].op == Op::Page || p.code[i].op == Op::Line)
                cout << "unvisited " << p.scripts[p.code[i].file] << " line=" << p.code[i].line
                     << endl;
            continue;
        }
        menu += choice;
        text += p.code[i].op == Op::Page || p.code[i].op == Op::Line;
    }
    assert(menu == all && all == 111 && text == 38880);
    assert(!p.connect());
    cout << "PASS DSF reached menus=" << menu << "/" << all << " dialogue=" << text
         << " missing media rejected" << endl;
}
