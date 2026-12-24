#pragma once
#include "machine.hpp"
#include <deque>

namespace winters {
// Two register values can share the same graph vertex when every future
// comparison gives the same result. Propagate comparison boundaries back
// through the control graph, shifting them across additions and dropping
// overwritten values. Only the verification key is reduced.
struct Dependencies {
    static constexpr unsigned globalBase = 65536u;
    using Boundary = pair<unsigned, int64_t>;
    bool hasTitle = false;
    struct Node {
        vector<u32> parents;
        set<Boundary> limits;
        unsigned dst = UINT32_MAX, src = UINT32_MAX;
        int delta = 0;
    };
    map<u32, Node> nodes;
    set<unsigned> exact;
    bool prepare(const Unit &unit) {
        const size_t n = unit.code.size();
        vector<u32> next(n + 1, u32(n));
        for (u32 i = 0; i < n; ++i) {
            auto &cmd = unit.code[i];
            switch (cmd.op) {
            case 0x10:
            case 0x11:
            case 0x19:
            case 0x20:
            case 0x30:
            case 0x31:
            case 0x4e:
            case 0x60:
            case 0x7f:
            case 0x80:
            case 0x8f:
                continue;
            case 0x88:
                if (cmd.a != 101)
                    continue;
                break;
            }
            if (nodes.size() >= 65536)
                return false;
            nodes.try_emplace(i);
            next[i] = i;
            if (cmd.op == 0x68)
                i = u32(unit.menus.at(i).end - 1);
        }
        for (size_t i = n; i-- > 0;)
            if (next[i] == n)
                next[i] = next[i + 1];

        // Locals begin at zero. A non-repeating addition can increase
        // the largest possible value only once. A loop with only positive
        // increments has no upper bound but still has a finite lower bound.
        vector<int> loops(n + 1);

        size_t title = n, block = n;
        for (size_t i = 0; i < n; ++i)
            if (unit.code[i].is(0x88, 101)) {
                hasTitle = true;
                block = title = i;
                while (block > 0 && !nodes.contains(u32(block - 1)))
                    --block;
                for (auto &[pc, to] : unit.edges)
                    if (pc < title && to > title)
                        block = title = n;
                for (auto &[pc, m] : unit.menus)
                    if (pc < title)
                        for (auto &ans : m.answers)
                            if (size_t(ans.result) > title)
                                block = title = n;
                break;
            }
        auto loop = [&](size_t from, size_t to) {
            if (to >= block && to <= title && from > title)
                return;
            if (to >= from)
                return;
            ++loops[to];
            --loops[from + 1];
        };
        for (auto &[pc, to] : unit.edges)
            loop(pc, to);
        for (auto &[pc, m] : unit.menus)
            for (auto &answer : m.answers)
                loop(pc, size_t(answer.result));
        struct Range {
            int64_t low = 0, high = 0, negative = 0, positive = 0;
        };
        map<unsigned, Range> bounds;
        int depth = 0;
        for (u32 i = 0; i < n; ++i) {
            depth += loops[i];
            auto [op, a, b, c, named] = unit.code[i];
            if (op == 0x150) {
                auto &v = bounds[a];
                auto init = Machine::literal(b);
                v.low = min<int64_t>(v.low, init);
                v.high = max<int64_t>(v.high, init);
            } else if (op == 0x551 || op == 0x552) {
                if (a != b) {
                    exact.insert(a);
                    exact.insert(b);
                    continue;
                }
                int delta = (op == 0x551 ? 1 : -1) * Machine::literal(c);
                auto &v = bounds[a];
                if (delta < 0)
                    v.negative += int64_t(delta) * (depth ? 4000000 : 1);
                else if (delta > 0)
                    v.positive += int64_t(delta) * (depth ? 4000000 : 1);
            }
        }

        deque<pair<u32, Boundary>> work;
        // If repeated arithmetic produces a large number of distinct
        // boundaries, preserve that register exactly at all vertices.
        map<unsigned, unsigned> count;
        auto add = [&](u32 pc, unsigned id, int64_t value) {
            if (exact.contains(id))
                return;
            if (id >= globalBase && (value <= INT32_MIN || value > INT32_MAX))
                return;
            if (id < globalBase) {
                auto &v = bounds[id];
                if (value <= v.low + v.negative || value > v.high + v.positive)
                    return;
            }
            if (++count[id] > 120000) {
                exact.insert(id);
                return;
            }
            Boundary limit{id, value};
            if (nodes.at(pc).limits.insert(limit).second)
                work.emplace_back(pc, limit);
        };
        for (auto &[pc, node] : nodes) {
            auto [op, a, b, c, named] = unit.code[pc];
            auto link = [&](size_t to) {
                if (next[to] < n)
                    nodes.at(next[to]).parents.push_back(pc);
            };
            if (op == 0x68) {
                for (auto &choice : unit.menus.at(pc).answers)
                    link(size_t(choice.result));
            } else if (op == 0x40 || op == 0x7e)
                link(unit.edges.at(pc));
            else if (op != 0x4f && op != 0x88) {
                link(pc + 1);
                if (auto it = unit.edges.find(pc); it != unit.edges.end())
                    link(it->second);
            }
            if (op == 0x150 || op == 0x250) {
                node.dst = a + (op == 0x250 ? globalBase : 0);
            } else if (op == 0x551 || op == 0x552 || op == 0xa51) {
                auto bank = op == 0xa51 ? globalBase : 0u;
                node.dst = a + bank;
                node.src = b + bank;
                if (a != b)
                    exact.insert(node.src);
                node.delta = (op == 0x552 ? -1 : 1) * Machine::literal(c);
                if (op == 0xa51 && node.delta > 0)
                    add(pc, node.src, int64_t(INT32_MAX) - node.delta + 1);
                if (op == 0xa51 && node.delta < 0)
                    add(pc, node.src, int64_t(INT32_MIN) - node.delta);
            } else if (op >= 0x470 && op <= 0x873) {
                auto id = b + (op >= 0x800 ? globalBase : 0);
                auto cmp = op & 255;
                auto value = Machine::literal(c);
                if (cmp == 0x70 || cmp == 0x72 || cmp == 0x75)
                    add(pc, id, value);
                if (cmp == 0x70 || cmp == 0x73 || cmp == 0x74)
                    add(pc, id, value + 1);
            }
        }
        size_t budget = 350000;
        while (!work.empty()) {
            if (!budget-- || work.size() > 100000)
                return false;
            auto [pc, bound] = work.front();
            work.pop_front();
            if (exact.contains(bound.first))
                continue;
            for (auto parent : nodes.at(pc).parents) {
                const auto &node = nodes.at(parent);
                if (node.dst == bound.first) {
                    if (node.src != UINT32_MAX)
                        add(parent, node.src, int64_t(bound.second) - node.delta);
                } else
                    add(parent, bound.first, bound.second);
            }
        }
        return true;
    }
    void reduce(State &state) const {
        if (state.cursor.unit || state.caller.unit || (hasTitle && !state.titleSeen))
            return;
        auto it = nodes.find(u32(state.cursor.pc));
        if (it == nodes.end())
            return;
        auto &limits = it->second.limits;
        auto representative = [&](unsigned id, int64_t value) -> int64_t {
            if (exact.contains(id))
                return value;
            auto next = limits.upper_bound({id, value});
            if (value < 0) {
                if (next == limits.end() || next->first != id || next->second > 0)
                    return 0;
                return next->second - 1;
            }
            if (next == limits.begin())
                return 0;
            --next;
            return next->first == id && next->second > 0 ? next->second : 0;
        };
        auto reduceBank = [&](Variables &vars, unsigned bank) {
            for (auto &[id, value] : vars)
                value = representative(bank + id, value);
            erase_if(vars, [](const auto &item) { return item.second == 0; });
        };
        reduceBank(state.local, 0);
        reduceBank(state.global, globalBase);
    }
};
} // namespace winters
