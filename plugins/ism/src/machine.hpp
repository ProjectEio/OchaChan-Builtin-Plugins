#pragma once
#include "program.hpp"
#include <charconv>
#include <deque>

namespace ism {
struct Machine : Stack {
    const Program *program = nullptr;
    map<int32_t, Value> flags, settings;
    map<int32_t, int32_t> options;
    deque<Fiber> fibers;
    u32 sequence = 0;
    u64 ticks = 0;
    size_t cycles = 0, yieldCycles = 0;
    bool stopped = false;
    string issue;
    const Module *origin = nullptr;
    u32 address = 0;
    bool fail(string detail) {
        if (issue.empty()) {
            auto location = origin ? origin->name + "+" + to_string(address) : "ISM";
            issue = location + " " + detail;
        }
        return false;
    }
    bool enable(const Module &m) {
        if (shared.contains(&m))
            return true;
        auto &vars = shared[&m];
        vars.resize(m.globals);
        return true;
    }
    bool begin(const Program &p, const Module &m, u32 fn, vector<Value> args = {}) {
        program = &p;
        enable(m);
        stack = std::move(args);
        return enter(m, fn);
    }
    bool begin(const Program &p) {
        auto &module = p.modules.at(p.entry);
        return begin(p, module, module.boot == invalid ? 0 : module.boot);
    }
    bool dispatch(u32 index) {
        auto &m = *calls.back().source;
        if (!(index & 0x80000000))
            return enter(m, index);
        auto &key = m.imports.at(index & 0x7fffffff);
        const Module *unit = nullptr;
        u32 id = 0;
        for (auto &[current, variables] : shared) {
            auto it = current->exports.find(key);
            if (it == current->exports.end())
                continue;
            if (unit)
                return fail("ISM 重复导出 " + utf8(key));
            unit = current;
            id = it->second;
        }
        if (!unit)
            return fail("ISM 未提供导入函数 " + utf8(key));
        auto sep = key.rfind('%');
        if (sep != string::npos) {
            unsigned arity;
            auto end = key.data() + key.size();
            auto r = from_chars(key.data() + sep + 1, end, arity);
            if (r.ec != errc{} || r.ptr != end || unit->functions[id].args != arity)
                return false;
        }
        return enter(*unit, id);
    }
    bool changeModule() {
        int mode;
        string file;
        if (!take(mode) || !take(file) || (mode != 0 && mode != 1) || file.empty() ||
            file.find(char(0)) != file.npos)
            return false;
        file = resourceName(utf8(file));
        auto it = program->modules.find(file);
        if (it == program->modules.end())
            return fail("ISM 模块引用无法解析");
        auto &module = it->second;
        if (!mode)
            return enable(module) && push(0);
        auto uses = [&](const Fiber &f) {
            return !f.done && any_of(f.calls.begin(), f.calls.end(),
                                     [&](auto &v) { return v.source == &module; });
        };
        if (uses(*this) || any_of(fibers.begin(), fibers.end(), uses))
            return false;
        if (!shared.erase(&module))
            return false;
        return push(0);
    }
    bool reference(const Module::Op &op) {
        u32 index = op.arg;
        if (op.dimensions) {
            int extra;
            if (op.dimensions != 1 || !take(extra) || extra < 0 ||
                u32(extra) > 0x7fffffffu - (index & 0x7fffffffu))
                return false;
            index += u32(extra);
        }
        if (op.kind == 0x3a || op.kind == 0x3b || op.kind == 0x3e || op.kind == 0x3f) {
            if (!variable(index))
                return false;
            return push(int32_t(index));
        }
        auto *v = variable(index);
        return v && pushCopy(*v);
    }
    bool control(const Module::Op &op) {
        auto &f = calls.back();
        auto &fn = record();
        auto k = op.kind;
        int n;
        if (k == 0x23)
            return dispatch(op.arg);
        if (k == 0x25)
            return leave();
        if (k == 0x2e)
            return changeModule();
        if (k == 0x2f) {
            stopped = done = true;
            return true;
        }
        if (k == 0x28) {
            if (!take(n) || fibers.size() >= 32 || allocated > 32768 || sequence >= 100000)
                return false;
            auto var = variable(u32(n));
            if (!var)
                return false;
            *var = int32_t(++sequence);
            for (const auto &v : stack)
                if (!charge(v))
                    return false;
            for (const auto &frame : calls)
                for (const auto &v : frame.locals)
                    if (!charge(v))
                        return false;
            Fiber child = static_cast<const Fiber &>(*this);
            child.id = sequence;
            child.wake = ticks;
            child.stack.emplace_back(int32_t(0));
            fibers.push_back(std::move(child));
            return push(int32_t(sequence));
        }
        if (k == 0x29) {
            if (!take(n))
                return false;
            if (n > 0 && u32(n) == id) {
                done = true;
                return true;
            }
            if (n > 0)
                erase_if(fibers, [&](auto &v) { return v.id == u32(n); });
            return push(0);
        }
        auto dest = op.arg;
        if (k == 0x0f) {
            if (!take(n))
                return false;
            auto &br = f.source->branches[op.arg];
            auto it = br.targets.find(u32(n));
            dest = it == br.targets.end() ? br.otherwise : it->second;
        } else if (k == 0x21) {
            if (!take(n))
                return false;
            if (n)
                return true;
        } else if (k != 0x20 && k != 0x24)
            return false;
        if (dest < fn.first || dest >= fn.end)
            return false;
        f.pc = dest;
        return true;
    }

    bool store(u8 kind) {
        int key;
        Value v;
        if (kind == 0xf7)
            return push(int32_t(u32(ticks)));
        if (kind == 0xf0 || kind == 0xf4) {
            if (!pop(v) || !take(key) || !charge(v))
                return false;
            auto &table = kind == 0xf0 ? flags : settings;
            if (table.size() >= 131072 && !table.contains(key))
                return false;
            table.insert_or_assign(key, std::move(v));
            return push(0);
        }
        if (kind == 0xf1 || kind == 0xf5) {
            if (!take(key))
                return false;
            auto &table = kind == 0xf1 ? flags : settings;
            auto it = table.find(key);
            if (it != table.end())
                return pushCopy(it->second);
            if (kind == 0xf1)
                return push(0);
            if (key == 4096)
                return pushCopy(origin->name);
            if (key == 4097)
                return push(int(address));
            if (key == 256)
                return push(100);
            if (key == 48 || key == 51 || key == 24)
                return push(0);
            return false;
        }
        if (kind == 0xf2) {
            int value;
            if (!take(value) || !take(key))
                return false;
            switch (key) {
            case 1:
            case 7:
            case 14:
                return push(-1);
            case 4:
            case 5:
            case 6:
            case 128:
            case 129: {
                int old = options[key];
                options[key] = value;
                return push(old);
            }
            case 130:
                return push(options[128]);
            default:
                return false;
            }
        }
        return false;
    }
    static size_t jumpChar(string_view s, size_t pos) {
        auto c = u8(s[pos]);
        return pos + (((c >= 0x81 && c <= 0x9f) || (c >= 0xe0 && c <= 0xfc)) && pos + 1 < s.size()
                          ? 2
                          : 1);
    }
    bool stringOp(u8 kind) {
        int mode = 0, first = 0, count = 0;
        string str;
        if (kind == 0x46) {
            Value arg;
            if (!pop(arg) || !take(str))
                return false;
            size_t pos = str.find('%');
            if (pos == str.npos || pos + 1 >= str.size())
                return false;
            size_t end = pos + 1;
            bool zero = str[end] == '0';
            int width = 0;
            while (end < str.size() && str[end] >= '0' && str[end] <= '9') {
                width = width * 10 + (str[end++] - '0');
                if (width > 256)
                    return false;
            }
            if (end == str.size() || str.find('%', end + 1) != str.npos)
                return false;
            string rendered;
            if (str[end] == 's' && arg.index() == 1)
                rendered = std::move(get<string>(arg));
            else if (arg.index() == 0 && (str[end] == 'd' || str[end] == 'u')) {
                auto n = get<int32_t>(arg);
                rendered = str[end] == 'd' ? to_string(n) : to_string(u32(n));
            } else
                return false;
            if (rendered.size() < size_t(width)) {
                bool neg = zero && rendered.starts_with('-');
                rendered.insert(neg ? 1 : 0, width - rendered.size(), zero ? '0' : ' ');
            }
            str.replace(pos, end + 1 - pos, rendered);
            return str.size() <= 16384 && pushCopy(str);
        }
        if (kind == 0x44 && (!take(count) || !take(first) || first < 0 || count < 0))
            return false;
        if (!take(str))
            return false;
        if (depth() && (kind == 0x44 || stack.back().index() == 0)) {
            if (!take(mode) || mode < 0 || mode > 1)
                return false;
        }
        if (!mode) {
            if (kind == 0x43)
                return push(int(str.size()));
            return pushCopy(str.substr(min(str.size(), size_t(first)), size_t(count)));
        }
        size_t p = 0;
        int chars = 0;
        while (p < str.size() && (kind == 0x43 || chars < first)) {
            p = jumpChar(str, p);
            ++chars;
        }
        if (kind == 0x43)
            return push(chars);
        auto begin = p;
        while (p < str.size() && count-- > 0)
            p = jumpChar(str, p);
        return pushCopy(str.substr(begin, p - begin));
    }
    bool core(const Module::Op &op) {
        u8 k = op.kind;
        if ((k >= 0x0b && k <= 0x0e) || (k >= 0x10 && k <= 0x1d))
            return binary(k);
        if ((k >= 0x38 && k <= 0x3f))
            return reference(op);
        if (k == 0x0f || (k >= 0x20 && k <= 0x29) || k == 0x2e || k == 0x2f)
            return control(op);
        if ((k >= 0xf0 && k <= 0xf2) || k == 0xf4 || k == 0xf5 || k == 0xf7)
            return store(k);
        int x;
        switch (k) {
        case 0x05:
        case 0x06:
            if (!depth())
                return false;
            stack.pop_back();
            return true;
        case 0x1e:
        case 0x1f:
            if (!take(x))
                return false;
            return push(k == 0x1e ? int32_t(!x) : int32_t(0u - u32(x)));
        case 0x30:
            return push(int32_t(op.arg));
        case 0x31: {
            int rate = 0;
            if (!settings.contains(17) || settings.at(17).index() != 0)
                return false;
            rate = get<int32_t>(settings.at(17));
            if (rate < 1 || rate > 1000)
                return false;
            auto ms = int64_t(int32_t(op.arg)) * 1000 / rate;
            return ms >= INT32_MIN && ms <= INT32_MAX && push(int(ms));
        }
        case 0x32:
            return pushCopy(op.number);
        case 0x33:
        case 0x45:
            return pushCopy(op.literal);
        case 0x35:
        case 0x36:
            return true;
        case 0x37: {
            if (!take(x))
                return false;
            auto v = variable(u32(x));
            return v && pushCopy(*v);
        }
        case 0x40:
        case 0x41:
        case 0x42:
            if (!depth())
                return false;
            stack.back() = int32_t(stack.back().index() == unsigned(k - 0x40));
            return true;
        case 0x43:
        case 0x44:
        case 0x46:
            return stringOp(k);
        case 0x50:
            return depth() != 0;
        case 0x52:
            return pushCopy(to_string(address));
        case 0xfa:
            return depth() && pushCopy(stack.back());
        case 0xfb:
        case 0xfe:
            return true;
        default:
            return false;
        }
    }
    const Module::Op *nextOp() {
        if (done || stopped || calls.empty())
            return nullptr;
        auto &f = calls.back();
        if (f.pc < record().first || f.pc >= record().end || ++cycles - yieldCycles > 5000000 ||
            stack.size() > 8192) {
            fail("ISM 指令范围或执行步数超限");
            return nullptr;
        }
        const auto &op = f.source->ops[f.pc++];
        origin = f.source;
        address = op.offset;
        return &op;
    }
};
} // namespace ism
