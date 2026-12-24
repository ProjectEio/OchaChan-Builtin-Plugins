#pragma once
#include "dependencies.hpp"

namespace winters {
struct Routes {
    size_t states = 0, steps = 0, choices = 0, finishes = 0, menus = 0, dialogue = 0;
    size_t verifiedChapters = 0;
    vector<u8> reached;

    // Build a finite graph of input states. A backwards edge can be an
    // intentional repeat menu. Every vertex must still have a path out.
    bool inspect(Scripts &game, const Variables &profile = {}) {
        Dependencies tests;
        if (!tests.prepare(game.unit))
            return game.fail("条件依赖过多");
        reached.resize(game.unit.code.size());
        for (auto &[id, u] : game.chapters)
            if (!check(game, tests, id, profile))
                return false;
        return check(game, tests, 0, profile);
    }

  private:
    struct Node {
        vector<u32> parents;
        bool exit = false;
    };
    bool check(Scripts &game, const Dependencies &deps, unsigned start, const Variables &profile) {
        map<vector<int64_t>, u32> seen;
        vector<Node> graph;
        vector<pair<u32, State>> pending;
        vector<u32> leaves;
        size_t stored = 0, inFlight = 0;
        auto schedule = [&](State state) -> u32 {
            State key = state;
            if (!start)
                deps.reduce(key);
            vector<int64_t> signature{key.cursor.unit, int64_t(key.cursor.pc), key.caller.unit,
                                      int64_t(key.caller.pc), key.titleSeen};
            for (auto [id, value] : key.local) {
                signature.push_back(id);
                signature.push_back(value);
            }
            for (auto [id, value] : key.global) {
                signature.push_back(id + 65536u);
                signature.push_back(value);
            }
            auto [it, fresh] = seen.emplace(std::move(signature), u32(graph.size()));
            if (fresh) {
                stored += it->first.size();
                inFlight += state.local.size() + state.global.size();
                graph.emplace_back();
                pending.emplace_back(it->second, std::move(state));
                ++states;
            }
            return it->second;
        };
        State initial;
        initial.cursor.unit = start;
        initial.global = profile;
        schedule(std::move(initial));
        bool visible = false;
        while (!pending.empty()) {
            auto [from, state] = std::move(pending.back());
            pending.pop_back();
            inFlight -= state.local.size() + state.global.size();
            const auto &u = game.get(state.cursor.unit);
            auto choice = u.menus.find(state.cursor.pc);
            if (choice != u.menus.end() && !state.cursor.unit && !reached[state.cursor.pc]) {
                reached[state.cursor.pc] = 1;
                ++menus;
            }
            auto n = choice == u.menus.end() ? 1 : choice->second.answers.size();
            for (size_t i = 0; i < n; ++i) {
                Machine run;
                run.scripts = &game;
                static_cast<State &>(run) = state;
                if (choice != u.menus.end()) {
                    if (run.tick() != Signal::Choice || !run.choose(int(i)))
                        return game.fail("菜单目标无效");
                    ++choices;
                }
                size_t pages = 0;
                for (;;) {
                    if (++steps > 50000000 || run.ticks > 300000 || pages > 131072)
                        return game.fail("连续指令过多或没有可用出口");
                    auto action = run.tick();
                    if (action == Signal::Invalid)
                        return game.fail(run.error);
                    if (action == Signal::Finish) {
                        if (!graph[from].exit)
                            leaves.push_back(from);
                        graph[from].exit = true;
                        ++finishes;
                        break;
                    }
                    if (!run.at.unit && !reached[run.at.pc]) {
                        reached[run.at.pc] = 1;
                        menus += action == Signal::Choice;
                        dialogue += action == Signal::Dialogue;
                    }
                    if (action == Signal::Choice) {
                        run.cursor = run.at;
                        auto to = schedule(run);
                        if (states > 120000 || stored > 3200000 || inFlight > 250000 ||
                            choices > 500000)
                            return game.fail("分支验证超出容量上限");
                        graph[to].parents.push_back(from);
                        break;
                    }
                    if (action == Signal::Dialogue)
                        visible = true;
                    pages += action != Signal::Continue;
                }
            }
        }
        if (!visible)
            return game.fail("脚本没有可见对白");
        for (size_t i = 0; i < leaves.size(); ++i)
            for (auto parent : graph[leaves[i]].parents)
                if (!graph[parent].exit) {
                    graph[parent].exit = true;
                    leaves.push_back(parent);
                }
        if (leaves.size() != graph.size())
            return game.fail("存在无法退出的选择");
        if (start)
            ++verifiedChapters;
        return true;
    }
};
} // namespace winters
