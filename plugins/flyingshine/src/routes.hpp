#pragma once
#include <deque>

namespace flyingshine {
// Menu vertices include the return stack and every value used by a future
// control instruction. Repeated inputs are legal when an exit is reachable.
struct Routes {
    struct Bounds {
        int64_t low = 0, high = 0, lo = INT32_MAX, hi = INT32_MIN, dec = 0, inc = 0;
        bool tested = false, arithmetic = false;
    };
    using Key = vector<int64_t>;
    struct Node {
        vector<unsigned> parents, dest;
        unsigned distance = UINT32_MAX;
    };
    vector<Node> graph;
    vector<u8> seen;
    map<string, Bounds> limits;
    size_t inputs = 0, steps = 0, menus = 0, lines = 0, animations = 0, films = 0, finishes = 0,
           reachable = 0;
    string error;
    bool reject(const Program &p, const Player &vm, string message) {
        if (vm.at < p.code.size()) {
            auto &ins = p.code[vm.at];
            error = p.scripts[ins.file] + " 第 " + to_string(ins.line) + " 行 ";
        }
        error += message;
        return false;
    }
    void bounds(const Program &p) {
        for (auto &[key, value] : p.variables) {
            auto &v = limits[key];
            v.low = v.high = value;
            if (auto it = p.profile.find(key); it != p.profile.end()) {
                v.low = min(v.low, int64_t(it->second));
                v.high = max(v.high, int64_t(it->second));
            }
        }
        limits["$b"].high = max<int64_t>(8, limits["$b"].high);
        for (auto &c : p.code) {
            if (c.op != Op::Assign && c.op != Op::Add && c.op != Op::Subtract &&
                c.op != Op::Conditional && c.op != Op::Unless)
                continue;
            auto &v = limits.at(c.name);
            if (c.op == Op::Assign) {
                v.low = min(v.low, int64_t(c.a));
                v.high = max(v.high, int64_t(c.a));
            } else if (c.op == Op::Conditional || c.op == Op::Unless) {
                v.tested = true;
                v.lo = min(v.lo, int64_t(c.a) - 1);
                v.hi = max(v.hi, int64_t(c.a) + 1);
            } else {
                int64_t delta = c.op == Op::Add ? int64_t(c.a) : -int64_t(c.a);
                v.dec = min(v.dec, delta);
                v.inc = max(v.inc, delta);
                v.arithmetic = true;
            }
        }
        // A monotonic counter past the final relevant comparison need
        // not grow in the graph key. Playback keeps its actual value.
        for (auto &[name, v] : limits) {
            if (v.dec < 0 || v.high + v.inc * Player::maxCycles > INT32_MAX)
                v.hi = INT32_MAX;
            if (v.inc > 0 || v.low + v.dec * Player::maxCycles < INT32_MIN)
                v.lo = INT32_MIN;
            if (!v.tested && v.arithmetic) {
                v.hi = INT32_MAX;
                v.lo = INT32_MIN;
            }
        }
        erase_if(limits, [](const auto &i) {
            return (!i.second.tested && !i.second.arithmetic) || i.first == "$b";
        });
    }
    Key key(const Player &vm) const {
        u32 loaded = 0, visible = 0, moving = 0;
        for (auto &[i, s] : vm.layers)
            if (!s.file.empty())
                loaded |= 1u << i;
        for (auto &[i, s] : vm.scene.sprites)
            visible |= 1u << i;
        for (auto &[i, s] : vm.moves)
            moving |= 1u << i;
        Key k{int64_t(vm.at), int(vm.window), loaded,        visible,
              moving,         vm.shown,       vm.filmActive, vm.rate};
        k.reserve(k.size() + limits.size() + vm.calls.size());
        for (auto &[name, b] : limits)
            k.push_back(clamp<int64_t>(vm.vars.at(name), b.lo, b.hi));
        for (auto n : vm.calls)
            k.push_back(int64_t(n));
        return k;
    }
    bool inspect(const Program &p) {
        bounds(p);
        seen.resize(p.code.size());
        if (p.title) {
            Player vm;
            vm.begin(p, true);
            while (vm.step()) {
                if (vm.cycles > 400000 || vm.mark.page > 20000 || !vm.choices.empty())
                    return reject(p, vm, "启动流程无法到达标题");
            }
            if (!vm.title)
                return reject(p, vm, "没有进入标题窗口");
        }
        map<Key, unsigned> points;
        vector<pair<unsigned, Player>> pending;
        vector<unsigned> exits;
        graph.emplace_back();
        Player start;
        start.begin(p);
        pending.emplace_back(0, std::move(start));
        size_t keys = 0;
        while (!pending.empty()) {
            auto [from, vm] = std::move(pending.back());
            pending.pop_back();
            auto n = vm.choices.empty() ? 1 : vm.choices.size();
            for (size_t i = 0; i < n; ++i) {
                Player run = vm;
                int pick = run.choices.empty() ? -1 : int(i);
                inputs += pick != -1;
                run.mark = {};
                run.cycles = 0;
                while (true) {
                    bool page = run.step(pick);
                    pick = -1;
                    if (steps + run.cycles > 95000000 || inputs > 200000 ||
                        run.cycles > Player::maxCycles)
                        return reject(p, run, "流程验证超过容量");
                    if (!page) {
                        if (!run.ended || !run.shown)
                            return reject(p, run, run.error.empty() ? "没有可见对白" : run.error);
                        ++finishes;
                        graph[from].dest.push_back(UINT32_MAX);
                        if (graph[from].distance == UINT32_MAX) {
                            graph[from].distance = 1;
                            exits.push_back(from);
                        }
                        break;
                    }
                    if (!seen[run.at]) {
                        seen[run.at] = 1;
                        menus += !run.choices.empty();
                        lines += p.code[run.at].op == Op::Page || p.code[run.at].op == Op::Line;
                        animations += run.timer > 0;
                        films += !run.movie.empty();
                    }
                    if (run.choices.empty())
                        continue;
                    auto [it, add] = points.emplace(key(run), unsigned(graph.size()));
                    unsigned to = it->second;
                    if (add) {
                        keys += it->first.size();
                        if (graph.size() > 75000 || keys > 2400000 || pending.size() > 4096 ||
                            (pending.size() + 1) * run.vars.size() > 400000)
                            return reject(p, run, "选择分支过多");
                        graph.emplace_back();
                        pending.emplace_back(to, std::move(run));
                    }
                    graph[from].dest.push_back(to);
                    graph[to].parents.push_back(from);
                    break;
                }
                steps += run.cycles;
            }
        }
        for (size_t i = 0; i < exits.size(); ++i) {
            auto &node = graph[exits[i]];
            for (auto parent : node.parents) {
                if (graph[parent].distance != UINT32_MAX)
                    continue;
                graph[parent].distance = node.distance + 1;
                exits.push_back(parent);
            }
        }
        reachable = exits.size();
        if (reachable != graph.size()) {
            error = "部分选择分支无法退出";
            return false;
        }
        return true;
    }
};
inline bool Player::validate(const Program &p) { return Routes{}.inspect(p); }
} // namespace flyingshine
