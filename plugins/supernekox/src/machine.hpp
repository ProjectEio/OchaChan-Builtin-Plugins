#pragma once
#include "state.hpp"
#include "runtime/scene_state.hpp"

namespace supernekox {
struct Player : State {
    const Program *program = nullptr;
    int width = 800, height = 600;
    Scene scene;
    Bookmark mark;
    string text;
    vector<Choice> choices;
    bool ended = false;
    u32 cycles = 0;
    size_t fault = 0;
    unsigned opcode = 0;
    struct Interaction {
        size_t before = 0, after = 0;
        array<int, 4> args{};
        string source;
        vector<Choice> items;
        bool hooks(Cursor &r) {
            before = r.word();
            after = r.word();
            return r.valid && r.module.address(before) && r.module.address(after);
        }
    };
    size_t onAdvance = 0;
    array<int, 4> advanceArgs{};
    bool inHook = false;
    void begin(const Program &p) {
        program = &p;
        width = p.boot.width;
        height = p.boot.height;
        scene.clearColor = 0xff000000;
        frames.emplace_back(p.boot);
    }
    bool message(Cursor &r, Interaction &event) {
        int mode, x;
        if (!expr(r, mode) || mode != 3 || !expr(r, x) || x || !literal(r, event.source) ||
            !event.hooks(r))
            return false;
        for (auto &arg : event.args)
            if (!expr(r, arg))
                return false;
        return true;
    }
    bool menu(Cursor &r, Interaction &event) {
        int mode, key, id, flags;
        if (!expr(r, mode) || mode != 4 || r.word() != 0xffff || !expr(r, key) || key ||
            !event.hooks(r) || !expr(r, id) || id < 0 || !expr(r, flags) || flags)
            return false;
        event.args = {id, flags, 0, 0};
        // Each item carries its own pool reference, destination and guard.
        // Disabled items still occupy bytes and must have valid jump targets.
        for (int count = 0; count <= 12; ++count) {
            auto token = r.byte();
            if (token == 0x80)
                return r.valid && !event.items.empty();
            if (token || count == 12)
                return false;
            string source;
            int enabled;
            if (!literal(r, source))
                return false;
            auto dest = r.word();
            if (!r.module.address(dest) || !expr(r, enabled))
                return false;
            if (!enabled)
                continue;
            event.items.push_back({std::move(source), int(dest)});
        }
        return false;
    }
    bool render(const Interaction &event) {
        if (event.items.empty())
            return format(event.source, text, true) &&
                   text.find_first_not_of(" \t\n") != string::npos;
        for (auto &item : event.items) {
            string label;
            if (!format(item.label, label, true) || label.empty() || label.size() > 512)
                return false;
            choices.push_back({std::move(label), item.result});
        }
        return true;
    }
    // The two addresses embedded in a page are in-module subroutines. They
    // can call other SNX modules, write globals or load resources. Never skip
    // an unknown callback and claim the page has executed.
    bool callback(size_t target, const array<int, 4> &args) {
        auto &caller = frames.back();
        size_t depth = frames.size(), level = caller.returns.size(), pc = caller.pc;
        if (inHook || level >= 64 || !caller.module->address(target))
            return false;
        auto params = caller.params;
        copy(args.begin(), args.end(), caller.params.begin() + 1);
        caller.returns.push_back(pc);
        caller.pc = target;
        inHook = true;
        for (unsigned steps = 0; steps < 16384 && ++cycles <= 524288; ++steps) {
            if (!run() || frames.size() < depth || ended)
                return false;
            if (frames.size() == depth && frames.back().returns.size() == level) {
                frames.back().params = params;
                inHook = false;
                return frames.back().pc == pc;
            }
        }
        return false;
    }
    bool run() {
        auto &frame = frames.back();
        const auto &unit = *frame.module;
        fault = frame.pc;
        Cursor r{unit, fault};
        opcode = r.byte();
        if (!r.valid)
            return false;
        size_t target = 0;
        int a = 0, b = 0, c = 0, d = 0;
        string name;
        auto commit = [&]() {
            if (!r.valid || !unit.boundary(fault, r.pos))
                return false;
            frame.pc = r.pos;
            return true;
        };
        auto destination = [&](size_t offset) {
            return unit.address(offset) && (offset <= fault || offset >= r.pos);
        };
        switch (opcode) {
        case 0x00:
            if (!expr(r, a, true))
                return false;
            break;
        case 0x01:
        case 0x02:
        case 0x04: {
            if (opcode == 0x02 && !expr(r, a))
                return false;
            auto dest = r.word();
            if (!destination(dest))
                return false;
            if (opcode == 0x04) {
                if (frame.returns.size() >= 64)
                    return false;
                frame.returns.push_back(r.pos);
            }
            if (opcode != 0x02 || a)
                target = dest;
            break;
        }
        case 0x06: {
            if (!expr(r, a) || !bindings.contains(a) || frames.size() >= 32)
                return false;
            const auto *module = program->script(bindings.at(a));
            if (!module)
                return false;
            Frame callee(*module);
            for (size_t i = 1; i <= 4; ++i)
                if (!expr(r, callee.params[i]))
                    return false;
            if (!commit())
                return false;
            frames.push_back(std::move(callee));
            return true;
        }
        case 0x07:
            if (!expr(r, a) || frame.returns.empty())
                return false;
            target = frame.returns.back();
            frame.returns.pop_back();
            frame.params[0] = a;
            break;
        case 0x09: {
            if (!literal(r, name) || !expr(r, a) || a < 0 || !expr(r, b) || b != 1 ||
                !frame.returns.empty())
                return false;
            auto *module = program->script({lower(name), a});
            if (!module || !commit())
                return false;
            frame = Frame(*module);
            return true;
        }
        case 0x0b:
        case 0x9a: {
            Interaction event;
            if (inHook || !(opcode == 0x0b ? menu(r, event) : message(r, event)) ||
                !destination(event.before) || !destination(event.after) || !commit())
                return false;
            for (auto &item : event.items)
                if (!destination(size_t(item.result)))
                    return false;
            onAdvance = event.after;
            advanceArgs = event.args;
            return callback(event.before, event.args) && render(event);
        }
        case 0x0c:
            if (!expr(r, a) || !frame.returns.empty() || !commit())
                return false;
            frames.pop_back();
            if (frames.empty())
                ended = true;
            else
                frames.back().params[0] = a;
            return true;
        case 0x0d: {
            if (!expr(r, a) || !expr(r, b) || a < 0 || b < 0 || a < b)
                return false;
            int idx = 0;
            while (r.valid) {
                auto dest = r.word();
                if (dest == 0xffff)
                    break;
                if (!unit.address(dest))
                    return false;
                if (idx++ == a - b)
                    target = dest;
            }
            if (!r.valid || !target || !destination(target))
                return false;
            break;
        }
        case 0x26:
            if (inHook || !literal(r, name) || !format(name, text, true) || text.empty())
                return false;
            break;
        case 0x30:
            if (!expr(r, a) || !expr(r, b) || !expr(r, c) || !expr(r, d) || u32(a) > 255 ||
                u32(b) > 255 || u32(c) > 255 || u32(d) > 255)
                return false;
            palette[a] = 0xff000000u | (u32(b) << 16) | (u32(c) << 8) | u32(d);
            break;
        case 0x60:
            if (!expr(r, a) || !literal(r, name) || !putString(a, std::move(name)))
                return false;
            break;
        case 0x64: {
            string value;
            if (!literal(r, name) || !expr(r, a) || !format(name, value, false) ||
                !putString(a, std::move(value)))
                return false;
            break;
        }
        case 0x70: {
            if (!literal(r, name) || !expr(r, a) || !expr(r, b) || !expr(r, c) || !expr(r, d) ||
                a < 0 || b < 0 || b > 65535 || !lower(name).ends_with(".gpc") ||
                name.find_first_of("/\\:") != string::npos)
                return false;
            Program::Key key{lower(name), a};
            if (c == 1 && d == 0) {
                if (!program->script(key))
                    return false;
            } else if (!c && d == 6) {
                if (!program->table(key))
                    return false;
            } else
                return false;
            bindings.insert_or_assign(b, std::move(key));
            break;
        }
        case 0x71:
            if (!expr(r, a) || !bindings.erase(a))
                return false;
            break;
        case 0x74: {
            if (!expr(r, a) || a != 4 || !expr(r, b) || !bindings.contains(b) || !expr(r, c) ||
                c < 0)
                return false;
            auto rows = program->table(bindings.at(b));
            if (!rows || size_t(c) >= rows->size() || !putString(0, (*rows)[c]))
                return false;
            break;
        }
        default:
            return false;
        }
        if (!commit())
            return false;
        if (target)
            frame.pc = target;
        return true;
    }
    bool step(int answer = -1) {
        if (!program || ended || mark.page >= 131072 || frames.empty())
            return false;
        if (choices.empty() ? answer != -1
                            : size_t(answer) >= choices.size() || mark.count >= mark.answers.size())
            return false;
        if (onAdvance) {
            if (!callback(onAdvance, advanceArgs))
                return false;
            onAdvance = 0;
        }
        if (!choices.empty()) {
            mark.answers[mark.count++] = u8(answer);
            frames.back().pc = size_t(choices[answer].result);
            choices.clear();
        }
        text.clear();
        for (int budget = 0; budget < 16384 && ++cycles <= 524288; ++budget) {
            if (!run() || ended)
                return false;
            if (!text.empty() || !choices.empty()) {
                ++mark.page;
                return true;
            }
        }
        return false;
    }
    bool restore(const Program &p, const string &, const Bookmark &save) {
        if (!save.page || save.page > 131072 || save.count > save.answers.size())
            return false;
        begin(p);
        while (mark.page < save.page) {
            if (!choices.empty() && mark.count >= save.count)
                return false;
            if (!step(choices.empty() ? -1 : save.answers[mark.count]))
                return false;
        }
        return mark.count == save.count;
    }
    static bool validate(Program &p) {
        Player start;
        start.begin(p);
        vector<pair<Player, int>> pending;
        pending.emplace_back(std::move(start), -1);
        u32 cost = 0, branches = 0;
        while (!pending.empty()) {
            auto [state, answer] = std::move(pending.back());
            pending.pop_back();
            auto before = state.cycles;
            for (;;) {
                bool ok = state.step(answer);
                answer = -1;
                if (cost + state.cycles - before > 1048576)
                    return false;
                if (!ok) {
                    if (!state.ended || !state.mark.page) {
                        char msg[128];
                        snprintf(msg, sizeof msg,
                                 "SNX 偏移 0x%zX 的指令 0x%02X、参数或资源暂不支持", state.fault,
                                 state.opcode);
                        p.error = msg;
                        return false;
                    }
                    break;
                }
                if (!state.choices.empty()) {
                    if (++branches > 1024 || pending.size() + state.choices.size() > 64)
                        return false;
                    for (int i = 0; i < int(state.choices.size()); ++i)
                        pending.emplace_back(state, i);
                    break;
                }
            }
            cost += state.cycles - before;
        }
        p.finishFingerprint();
        return true;
    }
};
} // namespace supernekox
