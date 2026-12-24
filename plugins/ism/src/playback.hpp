#pragma once
#include "canvas.hpp"

#include "progress.hpp"

namespace ism {
struct Cue {
    string stem, queue;
    bool repeat = false, changed = false;
    float gain = 1;
};
struct Player : Canvas {
    Scene scene;
    vector<Choice> choices;
    Progress mark{};
    array<Cue, 7> audio;
    string text, line;
    Input input, last;
    u32 timer = 0;
    bool ended = false, polled = false, manual = false, restored = false, legacy = false;
    int textX = 0, textY = 0;
    bool readInput(u8 opcode) {
        int k;
        if (!take(k))
            return false;
        polled = true;
        if (opcode == 0xc0) {
            if (k <= 0 || k > 255)
                return false;
            return push(input.key == k ? 128 : 0);
        }
        switch (k) {
        case 1:
            return push(input.x);
        case 2:
            return push(input.y);
        case 16:
        case 32:
        case 64:
            return push((input.button & (k >> 4)) != 0);
        default:
            return false;
        }
    }
    bool soundCommand(u8 op) {
        int slot, mode = 0;
        if ((op == 0xe0 && !take(mode)) || !take(slot) || slot < 1 || slot > 6)
            return false;
        auto &cue = audio.at(slot);
        if (op == 0xe1) {
            cue.stem.clear();
            cue.queue.clear();
            cue.changed = true;
        } else if (op == 0xe0) {
            string raw, file;
            if (!take(raw) || !resolve(raw, file, ".ogg", ".wav"))
                return fail("ISM 声音引用无法解析");
            file.resize(file.size() - 4);
            // The host audio decoder consumes an unambiguous extensionless name.
            if (program->find(file + ".ogg") && program->find(file + ".wav"))
                return false;
            if (mode == 0x10000001)
                cue.queue = file;
            else if (mode == 0 || mode == 1) {
                cue.stem = file;
                cue.changed = true;
                cue.repeat = mode == 1;
            } else
                return false;
        } else {
            int level;
            if (!take(level) || level < -10000 || level > 100)
                return false;
            cue.gain = level <= -10000 ? 0 : clamp(powf(10.f, level / 2000.f), 0.f, 1.f);
        }
        return push(0);
    }
    bool simpleText(u8 kind) {
        if (depth() && stack.back().index() == 1) {
            string s;
            if (!take(s) || s.find(char(0)) != s.npos)
                return false;
            line += s;
        } else if (kind == 0xb0) {
            int ch;
            if (!take(ch) || ch <= 0 || ch > 65535)
                return false;
            if (ch > 255)
                line += char(ch >> 8);
            line += char(ch);
        }
        if (line.size() > 8192)
            return false;
        if (kind == 0xb0)
            return true;
        if (line.empty())
            return false;
        text = utf8(line);
        line.clear();
        manual = true;
        return !text.empty();
    }
    bool message(u8 kind) {
        int flag;
        if (kind == 0xb0) {
            string raw;
            if (!take(flag) || flag != 0 || !take(raw) || raw.find(char(0)) != raw.npos)
                return false;
            text = utf8(raw);
            textX = textY = 0;
            for (size_t i = 0; i < raw.size();) {
                if (raw[i] == '\n') {
                    ++textY;
                    textX = 0;
                } else if (raw[i] != '\r')
                    ++textX;
                i = jumpChar(raw, i);
            }
            return push(0);
        }
        if (kind == 0xb2) {
            int y, x;
            if (!take(y) || !take(x) || !variable(u32(x)) || !variable(u32(y)))
                return false;
            *variable(u32(x)) = textX;
            *variable(u32(y)) = textY;
            return push(0);
        }
        return false;
    }
    bool execute(const Module::Op &op) {
        u8 k = op.kind;
        if (legacy && (k == 0x80 || k == 0xb0 || k == 0xd0))
            return simpleText(k);
        if ((k >= 0x83 && k <= 0x94) || k == 0xd0 || k == 0xd2)
            return graphics(k);
        if (k == 0xa0) {
            int ms;
            if (!take(ms) || ms < 0 || ms > 3600000)
                return false;
            // A zero sleep yields to the other script threads for one frame.
            wake = ticks + u32(ms ? ms : 16);
            return push(0);
        }
        if (k == 0xc0 || k == 0xc1)
            return readInput(k);
        if (k == 0xb0 || k == 0xb2)
            return message(k);
        if (k >= 0xe0 && k <= 0xe3)
            return soundCommand(k);
        return core(op);
    }
    bool resume() {
        while (!stopped && !done && !manual && wake <= ticks) {
            auto op = nextOp();
            if (!op || !execute(*op)) {
                if (op)
                    fail("ISM 指令或参数不支持 " + to_string(op->kind));
                return false;
            }
        }
        return true;
    }
    bool schedule() {
        if (!resume())
            return false;
        // Take each ready fiber out of the queue. An instruction may fork or
        // terminate a peer without invalidating a suspended frame.
        while (!stopped && !manual) {
            auto it = find_if(fibers.begin(), fibers.end(),
                              [&](auto &f) { return !f.done && f.wake <= ticks; });
            if (it == fibers.end())
                break;
            Fiber thread = std::move(*it);
            fibers.erase(it);
            swap(static_cast<Fiber &>(*this), thread);
            bool ok = resume();
            swap(static_cast<Fiber &>(*this), thread);
            if (!ok)
                return false;
            if (!thread.done)
                fibers.push_back(std::move(thread));
        }
        if (stopped || (!manual && done && fibers.empty())) {
            ended = true;
            return false;
        }
        if (!manual) {
            u64 due = done ? UINT64_MAX : wake;
            for (auto &t : fibers)
                due = min(due, t.wake);
            if (due <= ticks || due - ticks > 3600000)
                return false;
            timer = u32(due - ticks);
        }
        return true;
    }
    bool step(int choice = -1) {
        if (choice != -1 || ended || !issue.empty() || mark.page >= Progress::limit)
            return false;
        if (input != last) {
            if (mark.events.size() >= Progress::maxEvents)
                return fail("ISM 输入记录超限");
            mark.events.push_back({mark.page + 1, input});
            last = input;
        }
        if (manual)
            text.clear();
        for (auto &s : audio)
            s.changed = false;
        mark.offset = 0;
        restored = manual = polled = false;
        ticks += timer;
        timer = 0;
        if (!schedule())
            return false;
        yieldCycles = cycles;
        copied = 0;
        ++mark.page;
        return true;
    }
    bool start(const Program &p) {
        legacy = p.modules.at(p.entry).boot == invalid;
        return begin(p);
    }
    bool restore(const Program &p, const string &, const Progress &save) {
        if (!save.page || !save.valid() || !start(p))
            return false;
        size_t j = 0;
        while (mark.page < save.page) {
            if (j < save.events.size() && save.events[j].page == mark.page + 1) {
                input = save.events[j++].state;
                if (input == last || input.x < 0 || input.y < 0 || u32(input.x) >= width ||
                    u32(input.y) >= height || u32(input.button) > 7 || u32(input.key) > 255)
                    return false;
            }
            if (!step())
                return false;
        }
        if (save.offset && save.offset >= timer)
            return false;
        mark.offset = save.offset;
        restored = true;
        return j == save.events.size();
    }
    static bool validate(Program &p) {
        Player player;
        if (!player.start(p))
            return p.fail("ISM 启动调用无效");
        bool displayed = false;
        while (player.step()) {
            displayed |= player.visible() || !player.text.empty();
            if (player.polled && player.timer && displayed)
                return true;
            if (player.cycles > 5000000 || player.painted > 512u << 20)
                return p.fail("ISM 启动绘制超限");
        }
        if (!player.issue.empty())
            return p.fail(player.issue);
        return (player.ended && displayed) || p.fail("ISM 脚本未到达有效显示及结束位置");
    }
};
} // namespace ism
