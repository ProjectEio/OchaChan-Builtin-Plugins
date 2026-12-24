#pragma once
#include "script.hpp"
#include "runtime/scene_state.hpp"
namespace e3 {
struct Program : Archive {
    static constexpr auto entry = "data/scp/appaccess.txt";
    map<string, Script> units;
    size_t loaded = 0;
    const Script *unit(const string &key) {
        if (auto it = units.find(key); it != units.end())
            return &it->second;
        auto f = files.find(key);
        if (f == files.end()) {
            fail("缺少调用脚本 " + key);
            return nullptr;
        }
        if (f->second.size > (8u << 20) || (loaded += f->second.size) > (96u << 20) ||
            units.size() >= 4096) {
            fail("剧本超出容量限制");
            return nullptr;
        }
        Script script;
        auto b = f->second.read(8u << 20);
        if (!script.parse(key, b)) {
            fail(script.error);
            return nullptr;
        }
        hash(key);
        hash(string_view(reinterpret_cast<const char *>(b.data()), b.size()));
        auto [it, inserted] = units.emplace(key, std::move(script));
        return &it->second;
    }
};
struct Frame {
    const Script *script = nullptr;
    size_t pc = 0;
};
struct Flow {
    vector<Frame> stack;
    Program *game = nullptr;
    string error;
    bool ended = false;
    const Command *waiting = nullptr;
    const Command *current = nullptr;
    bool fail(const string &reason) {
        error = "E3 ";
        if (current && !stack.empty())
            error += stack.back().script->path + " 第 " + to_string(current->line) + " 行，";
        error += reason;
        return false;
    }
    bool call(const string &key) {
        if (stack.size() >= 128)
            return fail("调用层级过深");
        auto unit = game->unit(key);
        if (!unit) {
            error = game->error;
            return false;
        }
        stack.push_back({unit, 0});
        return true;
    }
    bool begin(Program &p) {
        game = &p;
        return call(Program::entry);
    }
    bool resume(size_t choice) {
        if (!waiting || choice >= waiting->items.size() || stack.empty())
            return fail("选项不存在");
        stack.back().pc = waiting->items[choice].target;
        waiting = nullptr;
        return true;
    }
    const Command *readNext() {
        if (waiting || ended)
            return nullptr;
        for (unsigned guard = 0; guard < 4096; guard++) {
            if (stack.empty()) {
                ended = true;
                return nullptr;
            }
            auto &frame = stack.back();
            if (frame.pc >= frame.script->code.size()) {
                fail("剧本执行越界");
                return nullptr;
            }
            current = &frame.script->code[frame.pc++];
            switch (current->op) {
            case Op::Jump:
                frame.pc = current->target;
                break;
            case Op::Select:
                waiting = current;
                return current;
            case Op::Call:
                if (!call(current->a))
                    return nullptr;
                break;
            case Op::Exit:
                stack.pop_back();
                current = nullptr;
                break;
            case Op::Title:
                ended = true;
                return nullptr;
            default:
                return current;
            }
        }
        fail("调用或跳转次数过多");
        return nullptr;
    }
};
} // namespace e3
