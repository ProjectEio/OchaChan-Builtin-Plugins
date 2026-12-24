#pragma once
#include "assets.hpp"
namespace cherry {
struct Frame {
    const Module *unit;
    u32 pc = 0;
};
struct Registers {
    // Both numeric banks survive subroutine calls. The SCW 3 library code
    // copies values between the two banks across module boundaries.
    map<u32, int32_t> global, local;
    map<u32, string> strings;
    vector<Frame> stack;
    const Script *program = nullptr;
    string issue;
    bool fail(string message) {
        if (issue.empty())
            issue = std::move(message);
        return false;
    }
    bool call(string name, bool jump = false) {
        name = Script::name(std::move(name));
        auto it = program->modules.find(name);
        if (it == program->modules.end())
            return fail("缺少脚本 " + name);
        if (jump)
            stack.pop_back();
        if (stack.size() >= 64)
            return fail("调用嵌套超限");
        stack.push_back({&it->second, 0});
        return true;
    }
    bool number(const Operand &item, int32_t &out) const {
        if (item.kind == Integer) {
            out = int32_t(item.data);
            return true;
        }
        if (item.kind != Global && item.kind != Local)
            return false;
        auto &slots = item.kind == Local ? local : global;
        auto it = slots.find(item.data);
        out = it == slots.end() ? 0 : it->second;
        return true;
    }
    bool stringValue(const Operand &item, string &out) const {
        if (item.kind == StringVariable) {
            auto it = strings.find(item.data);
            out = it == strings.end() ? string{} : it->second;
        } else if (item.kind == Text)
            out = stack.back().unit->strings.at(item.data);
        else
            return false;
        return true;
    }
    bool store(const Instruction &cmd) {
        if (cmd.args.size() != 2)
            return false;
        auto &to = cmd.args[0], &from = cmd.args[1];
        if (cmd.op == 0x17) {
            string value;
            if (to.kind != StringVariable || from.operation != 0x1300 ||
                !stringValue(from, value) || strings.size() >= 8192)
                return false;
            strings[to.data] = std::move(value);
            return true;
        }
        int32_t x;
        if ((to.kind != Global && to.kind != Local) || !number(from, x))
            return false;
        auto &bank = to.kind == Global ? global : local;
        if (bank.size() >= 65536)
            return false;
        if (cmd.operation == 0x1300)
            bank[to.data] = x;
        else if (cmd.operation == 0x2a00)
            bank[to.data] = int32_t(u32(bank[to.data]) + u32(x));
        else
            return false;
        return true;
    }
    bool compare(const Operand &a, const Operand &b, bool &out) const {
        int32_t left = 0, right = 0;
        if (a.kind == StringVariable || a.kind == Text) {
            string x, y;
            if (!stringValue(a, x) || !stringValue(b, y))
                return false;
            left = x.compare(y);
        } else if (!number(a, left) || !number(b, right))
            return false;
        switch (b.operation) {
        case 0x2400:
            out = left != right;
            break;
        case 0x2500:
            out = left == right;
            break;
        case 0x2200:
            out = left < right;
            break;
        default:
            return false;
        }
        return true;
    }
    bool condition(const Instruction &head) {
        auto &frame = stack.back();
        auto statement = &head;
        for (unsigned chain = 0; chain < 4096; ++chain) {
            auto &line = *statement;
            if (line.op == 0x51 || line.op == 0x53)
                return true;
            if ((line.op != 0x50 && line.op != 0x52) || line.relations.empty() ||
                line.relations.size() * 2 != line.args.size())
                return false;
            bool result = false;
            for (size_t pair = 0; pair < line.relations.size(); ++pair) {
                bool test;
                if (!compare(line.args[2 * pair], line.args[2 * pair + 1], test))
                    return false;
                if (!pair)
                    result = test;
                else if (line.relations[pair - 1] == 0x3300)
                    result = result && test;
                else
                    return false;
            }
            if (result)
                return true;
            if (line.target >= frame.unit->code.size())
                return false;
            frame.pc = line.target + 1;
            statement = &frame.unit->code[line.target];
        }
        return false;
    }
};
} // namespace cherry
