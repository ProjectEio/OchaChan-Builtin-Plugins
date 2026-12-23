#pragma once
#include "runtime/reader.hpp"

namespace cmvs {
using namespace ocha::playback;
// PS2A offsets are code-relative. Calls push a four-byte return address.
// References: Shizuku-in/cmvs-rs, cmvs-core/src/vm and render/message.
struct Op {
    u32 id, next, tag = 0, value = 0;
};
struct Program : Resources {
    map<u32, Op> code;
    vector<u32> labels;
    map<u32, string> strings;
    u32 start = 0;
    bool parse(const Bytes &b) {
        if (b.size() < 48 || memcmp(b.data(), "PS2A", 4))
            return false;
        auto d = [&](size_t i) { return le(&b[i]); };
        auto count = d(16), bytes = d(20), pool = d(28);
        start = d(32);
        if (d(4) != 48 || d(12) || d(24) || d(36) || count > 65536 || !bytes || bytes % 2 ||
            48 + 4ull * count + bytes + pool != b.size() || (d(40) && d(40) != b.size() - 48))
            return false;
        for (u32 i = 0; i < count; ++i)
            labels.push_back(d(48 + 4 * i));
        const u8 *p = &b[48 + 4 * count];
        const u8 *text = p + bytes;
        for (u32 i = 0; i < pool;) {
            u32 off = i;
            while (i < pool && text[i])
                ++i;
            if (i == pool || i - off > 8192 || strings.size() >= 100000)
                return false;
            auto line = utf8({reinterpret_cast<const char *>(text + off), i - off});
            if (line.find("\xef\xbf\xbd") != string::npos)
                return false;
            strings.emplace(off, std::move(line));
            ++i;
        }
        for (u32 i = 0; i < bytes;) {
            if (code.size() >= 150000)
                return false;
            Op op{le16(p + i), i + 2};
            switch (op.id) {
            case 0x200:
            case 0x201:
                if (i + 10 > bytes || le16(p + i + 8) != 0x20f)
                    return false;
                op.tag = le16(p + i + 2);
                op.value = le(p + i + 4);
                if (op.id == 0x200) {
                    if (op.tag != 0x100 && op.tag != 0x103)
                        return false;
                } else if (op.tag == 0x120) {
                    if (!strings.contains(op.value))
                        return false;
                } else if (op.tag != 0x122)
                    return false;
                op.next += 8;
                break;
            case 0x400:
            case 0x401:
            case 0x402:
                if (i + 6 > bytes)
                    return false;
                op.value = le(p + i + 2);
                op.next += 4;
                break;
            case 0x403:
            case 0x407:
                if (i + 10 > bytes)
                    return false;
                op.tag = le(p + i + 2);
                op.value = le(p + i + 6);
                op.next += 8;
                break;
            case 0x405:
            case 0x410:
            case 0x411:
            case 0x414:
                if (i + 4 > bytes)
                    return false;
                op.value = le16(p + i + 2);
                op.next += 2;
                if (op.id == 0x405 || op.id == 0x410) {
                    if (op.value >= labels.size())
                        return false;
                    op.value = labels[op.value];
                }
                if (op.id == 0x411 && op.value % 4)
                    return false;
                break;
            case 0x416:
            case 0x430:
            case 0x2152:
            case 0x2153:
                break;
            default:
                return false;
            }
            code.emplace(i, op);
            i = op.next;
        }
        if (!code.contains(start))
            return false;
        for (auto addr : labels)
            if (!code.contains(addr))
                return false;
        for (auto &[pc, op] : code)
            if (op.id >= 0x400 && op.id <= 0x410 && !code.contains(op.value))
                return false;
        fingerprint = ocha::runtime::fnv1a(b.data(), u32(b.size()));
        return true;
    }
};
struct Value {
    u32 raw = 0;
    bool str = false;
};
struct Machine {
    static constexpr int width = 1024, height = 576;
    const Program *src = nullptr;
    Scene scene;
    Bookmark mark;
    vector<Choice> choices;
    string text, pending;
    vector<Value> stack;
    vector<size_t> frames;
    Value reg;
    bool known = false, ended = false;
    u32 pc = 0, ticks = 0;
    size_t base() const { return frames.empty() ? 0 : frames.back(); }
    bool expression(const Op &op) {
        bool str = op.id == 0x201;
        if (op.tag == 0x103 || op.tag == 0x122) {
            if (op.value < 8 || op.value % 4 || op.value / 4 > base())
                return false;
            auto pos = base() - op.value / 4;
            if (frames.size() > 1 && pos < frames[frames.size() - 2])
                return false;
            reg = stack[pos];
            if (reg.str != str)
                return false;
        } else
            reg = {op.value, str};
        known = true;
        return true;
    }
    bool window(bool output) {
        if (stack.size() < base() + 3)
            return false;
        auto first = stack.size() - 3;
        auto arg = stack[first], id = stack[first + 1], slot = stack[first + 2];
        if (slot.str || slot.raw != 0 || id.str || arg.str != output)
            return false;
        stack.resize(first);
        known = false;
        if (!output) {
            if (arg.raw && arg.raw != 0xffffffffu)
                return false;
            if (pending.empty())
                return false;
            text = std::move(pending);
            pending.clear();
            ++mark.page;
            return true;
        }
        auto &s = src->strings.at(arg.raw);
        if (pending.size() + s.size() > 16384)
            return false;
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '\\') {
                if (++i == s.size() || s[i] != 'n')
                    return false;
                pending += '\n';
            } else if (s[i] == '{' || s[i] == '}')
                return false;
            else
                pending += s[i];
        }
        return true;
    }
    bool step(int choice = -1) {
        if (choice != -1 || !src || ended)
            return false;
        while (++ticks <= 250000) {
            auto it = src->code.find(pc);
            if (it == src->code.end())
                return false;
            const auto &op = it->second;
            pc = op.next;
            switch (op.id) {
            case 0x200:
            case 0x201:
                if (!expression(op))
                    return false;
                break;
            case 0x430:
                if (!known || stack.size() >= 4096)
                    return false;
                stack.push_back(reg);
                break;
            case 0x400:
            case 0x405:
            case 0x407:
                pc = op.value;
                break;
            case 0x401:
            case 0x402:
            case 0x403:
                if (!known || reg.str)
                    return false;
                if (op.id == 0x403 ? reg.raw == op.tag : (reg.raw != 0) == (op.id == 0x402))
                    pc = op.value;
                break;
            case 0x410:
                if (frames.size() >= 63 || stack.size() >= 4096)
                    return false;
                stack.push_back({pc, false});
                frames.push_back(stack.size());
                pc = op.value;
                break;
            case 0x411: {
                if (frames.empty() || base() != stack.size())
                    return false;
                pc = stack.back().raw;
                stack.pop_back();
                frames.pop_back();
                if (stack.size() < base() + op.value / 4)
                    return false;
                stack.resize(stack.size() - op.value / 4);
                break;
            }
            case 0x414:
                ended = frames.empty() && stack.empty() && pending.empty();
                return false;
            case 0x416:
                break;
            case 0x2152:
                if (!window(true))
                    return false;
                break;
            case 0x2153:
                return window(false);
            default:
                return false;
            }
        }
        return false;
    }
    bool restore(const Program &p, const string &, const Bookmark &save) {
        if (!save.page || save.page > 50000 || save.count)
            return false;
        src = &p;
        pc = p.start;
        while (mark.page < save.page)
            if (!step())
                return false;
        return true;
    }
};
struct Runtime : Reader<Machine, Program> {
    Runtime() : Reader("cmvs") {}
    int onParse(ocha_session env) {
        stop();
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        path = ocha_data_dir(env);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        if (!lower(entry).ends_with(".ps3"))
            return ocha_index_only(env, "CMVS 目前只执行单独的明文 PS2A");
        auto dir = entry.substr(0, entry.rfind('/') + 1);
        auto list = ocha_list_files(env, ".ps3");
        char name[1025];
        while (ocha_next_path(&list, name, sizeof(name)) > 0)
            if (entry != name && string_view(name).starts_with(dir))
                return ocha_index_only(env, "无法确定多个 PS3 的主入口");
        auto full = path + "/" + entry;
        auto n = fileSize(full);
        if (n > 16u << 20 || !arc.parse(Entry{full, 0, u32(n)}.read()))
            return ocha_index_only(env, "PS2A 布局、标签、操作数或指令不支持");
        Machine test;
        test.src = &arc;
        test.pc = arc.start;
        while (test.step()) {
        }
        if (!test.ended || !test.mark.page || test.mark.page > 50000)
            return ocha_index_only(env, "PS2A 调用栈、文本窗口或结束状态无效");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "CMVS PS2A");
        return OCHA_READY;
    }
};
} // namespace cmvs
