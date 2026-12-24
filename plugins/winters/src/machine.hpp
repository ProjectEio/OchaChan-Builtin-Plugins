#pragma once
#include "scripts.hpp"
#include <compare>

namespace winters {
using Variables = map<unsigned, int64_t>;

struct Frame {
    unsigned unit = 0;
    size_t pc = 0;
    auto operator<=>(const Frame &) const = default;
};
struct State {
    Frame cursor, caller;
    Variables local, global;
    bool titleSeen = false;
    auto operator<=>(const State &) const = default;
};

enum class Signal { Continue, Dialogue, Choice, Delay, Input, Finish, Invalid };

struct Machine : State {
    const Scripts *scripts = nullptr;
    Frame at;
    array<bool, 3> switches{true, true, true};
    set<unsigned> changed;
    const Unit::Menu *options = nullptr;
    size_t ticks = 0;
    bool ended = false;
    string error;
    const Unit &source() const { return scripts->get(at.unit); }
    const Unit::Command &instruction() const { return source().code[at.pc]; }
    void begin(const Scripts &data, unsigned unit = 0) {
        scripts = &data;
        cursor = {unit, 0};
    }
    static int64_t read(const Variables &bank, unsigned id) {
        auto it = bank.find(id);
        return it == bank.end() ? 0 : it->second;
    }
    static void write(Variables &bank, unsigned id, int64_t result) {
        if (result)
            bank[id] = result;
        else
            bank.erase(id);
    }
    static int32_t literal(unsigned n) { return n < 32768 ? int32_t(n) : int32_t(n) - 65536; }
    bool choose(int id) {
        if (!options || size_t(id) >= options->answers.size())
            return false;
        cursor.pc = size_t(options->answers[id].result);
        options = nullptr;
        return true;
    }
    Signal bad(const char *reason) {
        error = reason;
        return Signal::Invalid;
    }
    Signal finish() {
        ended = true;
        return Signal::Finish;
    }
    bool test(const Unit::Command &cmd) const {
        auto v = read(cmd.op >= 0x800 ? global : local, cmd.b);
        auto rhs = literal(cmd.c);
        switch (cmd.op & 255) {
        case 0x70:
            return v == rhs;
        case 0x72:
            return v < rhs;
        case 0x73:
            return v > rhs;
        case 0x74:
            return v <= rhs;
        case 0x75:
            return v >= rhs;
        default:
            return false;
        }
    }
    // Execute exactly one original instruction. Media commands remain
    // visible to the renderer at the issuing unit and bytecode position.
    Signal tick() {
        if (!scripts || ended || options || !error.empty())
            return bad("执行状态无效");
        at = cursor;
        const auto &u = source();
        if (at.pc == u.code.size()) {
            if (caller.unit)
                return bad("子脚本调用没有返回");
            return finish();
        }
        if (at.pc > u.code.size() || ++ticks > 4000000)
            return bad("脚本位置或执行次数越界");
        auto &cmd = instruction();
        auto [op, a, b, c, named] = cmd;
        ++cursor.pc;
        switch (op) {
        case 0x40:
        case 0x7e:
            cursor.pc = u.edges.at(at.pc);
            break;
        case 0x41:
            if (caller.unit || !at.unit)
                return bad("调用栈无效");
            caller = cursor;
            cursor = {0, u.edges.at(at.pc)};
            break;
        case 0x4f:
            if (!caller.unit)
                return bad("没有返回位置");
            cursor = caller;
            caller = {};
            break;
        case 0x60:
            return Signal::Dialogue;
        case 0x68:
            options = &u.menus.at(at.pc);
            return Signal::Choice;
        case 0x80:
            if (a == 65535)
                return Signal::Input;
            if (a == 65530)
                break;
            return Signal::Delay;
        case 0x88:
            if (a <= 3)
                switches[a - 1] = b != 0;
            else if (a == 101) {
                if (caller.unit)
                    return bad("回看尚未返回就进入了标题");
                if (titleSeen)
                    return finish();
                titleSeen = true;
            }
            break;
        case 0x8f:
            break;
        case 0x150:
        case 0x250:
            if (op == 0x250)
                changed.insert(a);
            write(op == 0x150 ? local : global, a, literal(b));
            break;
        case 0x551:
        case 0x552:
        case 0xa51: {
            auto &bank = op == 0xa51 ? global : local;
            int64_t value = read(bank, b);
            value += op == 0x552 ? -literal(c) : literal(c);
            if (op == 0xa51 && (value < INT32_MIN || value > INT32_MAX))
                return bad("变量计算溢出");
            if (op == 0xa51)
                changed.insert(a);
            write(bank, a, value);
            break;
        }
        case 0x470:
        case 0x472:
        case 0x474:
        case 0x475:
        case 0x870:
        case 0x873:
            if (!test(cmd)) {
                auto dest = u.edges.find(at.pc);
                if (dest == u.edges.end())
                    return bad("条件为假时没有目标");
                cursor.pc = dest->second;
            }
            break;
        case 0x4e:
        case 0x7f:
        case 0x10:
        case 0x11:
        case 0x19:
        case 0x20:
        case 0x30:
        case 0x31:
            break;
        default:
            return bad("未支持的指令");
        }
        return Signal::Continue;
    }
};
} // namespace winters
