#pragma once
#include "runtime/reader.hpp"

namespace silkys {
using namespace ocha::playback;

// Silky's Plus MES has two little-endian directories, unlike the single
// AI6WIN table. All instruction addresses are relative to the code section.
struct Mes : Resources {
    Bytes file;
    u32 count = 0, base = 0;
    const u8 *code() const { return file.data() + base; }
    size_t size() const { return file.size() - base; }
    u32 address(u32 i) const { return le(file.data() + 8 + 4 * i); }
    u32 integer(size_t offset) const {
        auto p = code() + offset;
        return u32(p[0]) << 24 | u32(p[1]) << 16 | u32(p[2]) << 8 | p[3];
    }
    bool identify() {
        if (file.size() < 20)
            return false;
        count = le(file.data());
        auto entries = uint64_t(count) + le(file.data() + 4);
        if (!count || entries > (file.size() - 13) / 4)
            return false;
        base = u32(8 + entries * 4);
        return address(0) <= size() - 5 && code()[address(0)] == 0x19 &&
               integer(address(0) + 1) == 0;
    }
    bool validate() {
        if (count > 50000 || le(file.data() + 4))
            return false;
        // Check all targets, including those on a branch that is never taken.
        vector<bool> boundaries(size(), false);
        vector<u32> jumps;
        u32 messages = 0;
        for (size_t pc = 0; pc < size();) {
            boundaries[pc] = true;
            u8 op = code()[pc++];
            if (op == 0) {
                if (pc != size() || messages != count)
                    return false;
                for (auto target : jumps)
                    if (target >= size() || !boundaries[target])
                        return false;
                fingerprint = ocha::runtime::fnv1a(file.data(), u32(file.size()));
                return true;
            }
            if (op == 0x19 || op == 0x32 || op == 0x14 || op == 0x15) {
                if (size() - pc < 4)
                    return false;
                auto arg = integer(pc);
                if (op == 0x19) {
                    if (messages >= count || arg != messages || address(messages) != pc - 1)
                        return false;
                    ++messages;
                } else if (op != 0x32) {
                    if (jumps.size() >= 100000)
                        return false;
                    jumps.push_back(arg);
                }
                pc += 4;
            } else if (op == 0x0b || op == 0x33) {
                auto text = code() + pc;
                auto end = (const u8 *)memchr(text, 0, min<size_t>(8192, size() - pc));
                if (!end)
                    return false;
                pc += size_t(end - text) + 1;
            } else if (op == 0x1c) {
                if (pc == size() || code()[pc++] != 0)
                    return false;
            } else if (op != 0x18 && op != 0x34 && op != 0x35 && !(op >= 0x3a && op <= 0x43) &&
                       op != 0xfc && op != 0xfd)
                return false;
        }
        return false;
    }
};

struct Machine {
    static constexpr int width = 800, height = 600;
    const Mes *mes = nullptr;
    Scene scene;
    vector<Choice> choices;
    Bookmark mark;
    vector<u32> stack;
    string text, speaker;
    size_t pc = 0, operations = 0, bytes = 0;
    bool ended = false;

    bool binary(u8 op) {
        if (stack.size() < 2)
            return false;
        auto b = stack.back();
        stack.pop_back();
        auto &a = stack.back();
        switch (op) {
        case 0x34:
            a += b;
            break;
        case 0x35:
            a -= b;
            break;
        case 0x3a:
            a = a && b;
            break;
        case 0x3b:
            a = a || b;
            break;
        case 0x3c:
            a &= b;
            break;
        case 0x3d:
            a |= b;
            break;
        case 0x3e:
            a = int32_t(a) < int32_t(b);
            break;
        case 0x3f:
            a = int32_t(a) > int32_t(b);
            break;
        case 0x40:
            a = int32_t(a) <= int32_t(b);
            break;
        case 0x41:
            a = int32_t(a) >= int32_t(b);
            break;
        case 0x42:
            a = a == b;
            break;
        case 0x43:
            a = a != b;
            break;
        default:
            return false;
        }
        return true;
    }
    bool step(int answer = -1) {
        if (!mes || answer != -1 || ended)
            return false;
        text.clear();
        speaker.clear();
        bool message = false, name = false;
        while (pc < mes->size()) {
            if (++operations > 500000 || stack.size() > 1024 || bytes > 32u << 20 ||
                text.size() > 8192)
                return false;
            auto op = mes->code()[pc];
            if (op == 0 || op == 0x19) {
                if (!stack.empty() || name)
                    return false;
                if (message) {
                    if (text.empty() || mark.page >= 50000)
                        return false;
                    if (!speaker.empty())
                        text = speaker + "\n" + text;
                    ++mark.page;
                    return true;
                }
                if (!op) {
                    ended = true;
                    return false;
                }
                message = true;
                pc += 5;
                continue;
            }
            ++pc;
            if (op == 0x0b || op == 0x33) {
                auto raw = string_view((const char *)mes->code() + pc);
                pc += raw.size() + 1;
                bytes += raw.size();
                auto value = utf8(raw);
                if (value.find("\xef\xbf\xbd") != string::npos || name || !stack.empty())
                    return false;
                if (op == 0x33) {
                    if (!text.empty())
                        return false;
                    speaker = std::move(value);
                    name = true;
                } else {
                    if (!message)
                        return false;
                    text += value;
                }
            } else if (op == 0x18) {
                // Only the documented character-name forms of Exec are implemented.
                if (!name || stack.size() != 2 || stack[1] != 29 ||
                    (stack[0] != 11 && stack[0] != 15))
                    return false;
                stack.clear();
                name = false;
            } else if (op == 0x1c) {
                if (!message || name)
                    return false;
                text += '\n';
                ++pc;
            } else if (op == 0x32) {
                stack.push_back(mes->integer(pc));
                pc += 4;
            } else if (op == 0x14 || op == 0x15) {
                if (name || (op == 0x14 && stack.empty()))
                    return false;
                pc = op == 0x15 || !stack.back() ? mes->integer(pc) : pc + 4;
                if (op == 0x14)
                    stack.pop_back();
            } else if (op != 0xfc && op != 0xfd && !binary(op))
                return false;
        }
        return false;
    }
    bool restore(const Mes &file, const string &, const Bookmark &saved) {
        if (!saved.page || saved.page > 50000 || saved.count)
            return false;
        mes = &file;
        while (mark.page < saved.page)
            if (!step())
                return false;
        return true;
    }
};

struct Runtime : Reader<Machine, Mes> {
    Runtime() : Reader("silkys") {}
    static int archive(ocha_session env);
    int onParse(ocha_session env) {
        stop();
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!lower(entry).ends_with(".mes"))
            return archive(env);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_DECLINED;
        path = ocha_data_dir(env);
        auto full = path + "/" + entry;
        auto n = fileSize(full);
        if (!n || n > (16u << 20))
            return OCHA_DECLINED;
        arc.file = Entry{full, 0, u32(n)}.read();
        if (arc.file.size() != n || !arc.identify())
            return OCHA_DECLINED;
        auto folder = entry.substr(0, entry.rfind('/') + 1);
        auto list = ocha_list_files(env, ".mes");
        char file[1025];
        while (ocha_next_path(&list, file, sizeof(file)) > 0)
            if (string_view(file).starts_with(folder) && entry != file)
                return ocha_index_only(env, "暂不支持多个 Silky's MES 场景的调度");
        if (!arc.validate())
            return ocha_index_only(env, "Silky's MES 消息表、指令或跳转目标不受支持");
        Machine check;
        check.mes = &arc;
        while (check.step()) {
        }
        if (!check.mark.page || !check.ended) {
            auto error = "Silky's MES 无法完整执行，偏移 " + to_string(check.pc);
            return ocha_index_only(env, error.c_str());
        }
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "Silky's Plus MES");
        return OCHA_READY;
    }
};
} // namespace silkys
