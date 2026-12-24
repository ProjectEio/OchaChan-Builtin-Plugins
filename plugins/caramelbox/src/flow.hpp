#pragma once
#include "program.hpp"
namespace caramel {
struct Branch {
    const Unit *script = nullptr;
    u32 pc = 0;
    bool local = false;
};
struct Record {
    u32 page = 0, count = 0;
    array<u8, 256> answers{};
    // Actual dwell times preserve a pan running across many dialogue pages.
    // Timed waits come from bytecode and are not stored.
    u32 manual = 0;
    array<uint16_t, 8192> times{};
};
struct Flow {
    Program *game = nullptr;
    const Unit *unit = nullptr;
    u32 pc = 0, at = 0, rng = 0;
    string error;
    bool ended = false;
    map<const Unit *, vector<int>> locals;
    vector<int> globals;
    vector<Branch> stack;
    vector<Choice> choices;
    vector<u32> destinations;
    Record mark;
    uint64_t executed = 0;
    unsigned day = 0;
    bool fail(string why) {
        if (error.empty())
            error = "Caramel BOX " + (unit ? unit->file + " +" + to_string(at) + " " : string{}) +
                    std::move(why);
        return false;
    }
    bool enter(const Unit &u, u32 target) {
        if (!u.instructions.contains(target))
            return fail("跳转目标无效");
        unit = &u;
        pc = target;
        if (!locals.contains(unit))
            locals.emplace(unit, vector<int>(unit->variables.size()));
        return true;
    }
    bool begin(Program &p) {
        if (!p.scripts.contains("start.scb"))
            return fail("缺少启动剧本");
        game = &p;
        rng = p.fingerprint;
        globals.resize(p.globalCount);
        return enter(p.scripts.at("start.scb"), 0);
    }
    int read(const Value &v) const {
        return v.kind == 2 ? v.index : v.kind ? locals.at(unit)[v.index] : globals[v.index];
    }
    int &variable(const Value &v) { return v.kind ? locals.at(unit)[v.index] : globals[v.index]; }
    bool choose(int answer) {
        if (choices.empty())
            return answer == -1 || fail("当前没有选项");
        if (answer < 0 || size_t(answer) >= destinations.size() ||
            mark.count >= mark.answers.size())
            return fail("菜单选项越界");
        pc = destinations[answer];
        mark.answers[mark.count++] = u8(answer);
        choices.clear();
        destinations.clear();
        return true;
    }
    const Instruction *next() {
        while (!ended && ++executed <= 2000000) {
            auto it = unit->instructions.find(pc);
            if (it == unit->instructions.end()) {
                fail("剧本未正常终止");
                return nullptr;
            }
            at = pc;
            auto &in = it->second;
            pc = ++it == unit->instructions.end() ? u32(unit->code.size()) : it->first;
            auto &key = in.names[0];
            switch (in.op) {
            case Op::Jump:
                pc = in.dest;
                break;
            case Op::If: {
                bool yes = true;
                for (auto &test : in.tests) {
                    auto a = read(test.left), b = read(test.right);
                    yes &= test.comparison == 2 ? a == b : test.comparison == 6 ? a >= b : a <= b;
                }
                if (!yes)
                    pc = in.dest;
                break;
            }
            case Op::Set: {
                int64_t n = int64_t(read(in.lhs)) + read(in.rhs);
                if (n < INT32_MIN || n > INT32_MAX) {
                    fail("变量加法越界");
                    return nullptr;
                }
                variable(in.target) = int(n);
                break;
            }
            case Op::Random: {
                int max = read(in.lhs);
                if (max <= 0) {
                    fail("随机数范围无效");
                    return nullptr;
                }
                // Seeded per data set so replaying a bookmark selects the
                // same incidental images and visits the same conditional jumps.
                rng = rng * 1664525u + 1013904223u;
                variable(in.target) = int((u64(rng) * u32(max)) >> 32);
                break;
            }
            case Op::Day: {
                auto r = from_chars(key.data(), key.data() + key.size(), day);
                if (r.ec != errc() || r.ptr != key.data() + key.size() || day > 32767) {
                    fail("日期指令无效");
                    return nullptr;
                }
                if (game->scripts.contains("global.scb")) {
                    auto &vars = game->scripts.at("global.scb").variables;
                    auto it = find(vars.begin(), vars.end(), "day");
                    if (it != vars.end())
                        globals[size_t(it - vars.begin())] = int(day);
                }
                break;
            }
            case Op::Call:
            case Op::LocalCall: {
                if (stack.size() >= 64) {
                    fail("子程序嵌套过深");
                    return nullptr;
                }
                bool local = in.op == Op::LocalCall;
                stack.push_back({unit, pc, local});
                if (local)
                    pc = in.dest;
                else {
                    auto &sub = game->scripts.at("sub.scb");
                    if (!enter(sub, sub.labels.at(key)))
                        return nullptr;
                }
                break;
            }
            case Op::Return:
            case Op::LocalReturn: {
                if (stack.empty() || stack.back().local != (in.op == Op::LocalReturn)) {
                    fail("子程序返回类型不匹配");
                    return nullptr;
                }
                auto ret = stack.back();
                stack.pop_back();
                if (!enter(*ret.script, ret.pc))
                    return nullptr;
                break;
            }
            case Op::Transfer: {
                if (!stack.empty()) {
                    fail("子程序内部不能切换章节");
                    return nullptr;
                }
                if (!enter(game->scripts.at(key + ".scb"), 0))
                    return nullptr;
                break;
            }
            case Op::Choice:
                for (size_t i = 0; i < in.choices.size(); ++i) {
                    auto &option = in.choices[i];
                    if (!read(option.enabled))
                        continue;
                    choices.push_back({option.label, int(i)});
                    destinations.push_back(option.dest);
                }
                if (choices.empty()) {
                    fail("没有可用选项");
                    return nullptr;
                }
                return &in;
            case Op::End:
                if (!stack.empty()) {
                    fail("子程序缺少返回指令");
                    return nullptr;
                }
                ended = true;
                return nullptr;
            default:
                return &in;
            }
        }
        if (!ended)
            fail("控制流超过上限");
        return nullptr;
    }
};
} // namespace caramel
