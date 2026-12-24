#pragma once
#include "module.hpp"

namespace ism {
using Value = variant<int32_t, string, double>;
constexpr u32 invalid = UINT32_MAX;
struct Frame {
    const Module *source = nullptr;
    u32 function = 0, pc = 0;
    size_t base = 0;
    vector<Value> locals;
};
struct Fiber {
    vector<Value> stack;
    vector<Frame> calls;
    u32 id = 0;
    u64 wake = 0;
    bool done = false;
    size_t allocated = 0;
    const Module::Function &record() const {
        const auto &f = calls.back();
        return f.source->functions[f.function];
    }
    size_t depth() const { return stack.size() - calls.back().base; }
    bool enter(const Module &unit, u32 index) {
        if (index >= unit.functions.size() || calls.size() >= 128)
            return false;
        auto &desc = unit.functions[index];
        size_t size = desc.args + desc.locals;
        if ((calls.empty() ? stack.size() : depth()) < desc.args || allocated + size > 262144)
            return false;
        Frame call{&unit, index, desc.first, stack.size() - desc.args, {}};
        call.locals.resize(size);
        // ISM writes parameters to successive slots in stack-pop order.
        for (size_t i = 0; i < desc.args; ++i) {
            call.locals[i] = std::move(stack.back());
            stack.pop_back();
        }
        allocated += size;
        calls.push_back(std::move(call));
        return true;
    }
    Value result = int32_t(0);
    bool leave() {
        if (!depth())
            return false;
        result = std::move(stack.back());
        auto &f = calls.back();
        stack.resize(f.base);
        allocated -= f.locals.size();
        calls.pop_back();
        if (calls.empty())
            done = true;
        else
            stack.push_back(std::move(result));
        return true;
    }
};
struct Stack : Fiber {
    map<const Module *, vector<Value>> shared;
    size_t copied = 0;
    Value *variable(u32 index) {
        if (calls.empty())
            return nullptr;
        auto &f = calls.back();
        auto &values = (index & 0x80000000u) ? f.locals : shared.at(f.source);
        index &= 0x7fffffffu;
        return index < values.size() ? &values[index] : nullptr;
    }
    bool pop(Value &v) {
        if (!depth())
            return false;
        v = std::move(stack.back());
        stack.pop_back();
        return true;
    }
    bool take(int &n) {
        Value v;
        if (!pop(v) || v.index() != 0)
            return false;
        n = get<int32_t>(v);
        return true;
    }
    bool take(string &out) {
        Value v;
        if (!pop(v) || v.index() != 1)
            return false;
        out = std::move(get<string>(v));
        return true;
    }
    bool push(int32_t value) {
        stack.emplace_back(value);
        return true;
    }
    bool pushCopy(const Value &v) {
        if (!charge(v))
            return false;
        stack.push_back(v);
        return true;
    }
    bool charge(const Value &v) {
        if (auto s = get_if<string>(&v))
            copied += s->size();
        return copied <= (32u << 20);
    }
    static double numeric(const Value &v) {
        return v.index() == 0 ? double(get<int32_t>(v)) : get<double>(v);
    }
    bool binary(u8 op) {
        if (depth() < 2)
            return false;
        Value rhs = std::move(stack.back());
        stack.pop_back();
        auto &lhs = stack.back();
        if (op == 0x10) {
            auto i = get_if<int32_t>(&lhs);
            if (!i || !charge(rhs))
                return false;
            auto slot = variable(u32(*i));
            if (!slot)
                return false;
            *slot = rhs;
            lhs = std::move(rhs);
            return true;
        }
        if (lhs.index() == 1 || rhs.index() == 1) {
            if (lhs.index() != 1 || rhs.index() != 1)
                return false;
            if (op == 0x11) {
                auto &s = get<string>(lhs);
                auto &t = get<string>(rhs);
                if (s.size() + t.size() > 16384 || !charge(rhs))
                    return false;
                s += t;
            } else if (op == 0x16 || op == 0x19)
                lhs = int32_t((lhs == rhs) == (op == 0x16));
            else
                return false;
            return true;
        }
        // All int32 values are exact in double, including mixed-type comparisons.
        if (op >= 0x16 && op <= 0x1b) {
            const double a = numeric(lhs), b = numeric(rhs);
            switch (op) {
            case 0x16:
                lhs = int32_t(a == b);
                break;
            case 0x17:
                lhs = int32_t(a > b);
                break;
            case 0x18:
                lhs = int32_t(a < b);
                break;
            case 0x19:
                lhs = int32_t(a != b);
                break;
            case 0x1a:
                lhs = int32_t(a >= b);
                break;
            case 0x1b:
                lhs = int32_t(a <= b);
                break;
            }
            return true;
        }
        if (lhs.index() == 2 || rhs.index() == 2) {
            const double a = numeric(lhs), b = numeric(rhs);
            switch (op) {
            case 0x11:
                lhs = a + b;
                break;
            case 0x12:
                lhs = a - b;
                break;
            case 0x13:
                lhs = a * b;
                break;
            case 0x14:
                if (!b)
                    return false;
                lhs = a / b;
                break;
            default:
                return false;
            }
            return isfinite(get<double>(lhs));
        }
        int32_t a = get<int32_t>(lhs), b = get<int32_t>(rhs);
        switch (op) {
        case 0x0b:
            if (b < 0 || b >= 32)
                return false;
            lhs = int32_t(u32(a) << b);
            break;
        case 0x0c:
            lhs = int32_t(a && b);
            break;
        case 0x0d:
            lhs = int32_t(a || b);
            break;
        case 0x0e:
            lhs = a ^ b;
            break;
        case 0x11:
            lhs = int32_t(u32(a) + u32(b));
            break;
        case 0x12:
            lhs = int32_t(u32(a) - u32(b));
            break;
        case 0x13:
            lhs = int32_t(u32(a) * u32(b));
            break;
        case 0x14:
        case 0x15:
            if (!b || (a == INT32_MIN && b == -1))
                return false;
            lhs = op == 0x14 ? a / b : a % b;
            break;
        case 0x1c:
            lhs = a & b;
            break;
        case 0x1d:
            lhs = a | b;
            break;
        default:
            return false;
        }
        return true;
    }
};
} // namespace ism
