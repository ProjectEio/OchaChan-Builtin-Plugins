#pragma once
#include "runtime/reader.hpp"
#include <variant>

namespace fvp {
using namespace ocha::playback;
struct Hcb : Resources {
    struct SystemCall {
        string name;
        unsigned arguments;
    };
    Bytes data;
    u32 end = 0, start = 0, globals = 0;
    int width = 0, height = 0;
    vector<SystemCall> table;
    string title;
    vector<bool> boundary;

    bool stringAt(u32 &cursor, u32 stop, string &out) const {
        if (cursor >= stop)
            return false;
        auto n = data[cursor++];
        if (n > stop - cursor)
            return false;
        auto s = string_view(reinterpret_cast<const char *>(data.data() + cursor), n);
        cursor += n;
        if (!s.empty() && !s.back())
            s.remove_suffix(1);
        if (s.find('\0') != s.npos)
            return false;
        out = utf8(s);
        return out.find("\xef\xbf\xbd") == string::npos;
    }
    bool parse() {
        if (data.size() < 20)
            return false;
        end = le(data.data());
        if (end <= 4 || end > data.size() - 15)
            return false;
        auto p = data.data() + end;
        start = le(p);
        globals = le16(p + 4) + le16(p + 6);
        constexpr unsigned sizes[][2] = {{640, 480},   {800, 600},   {1024, 768},  {1280, 960},
                                         {1600, 1200}, {640, 480},   {1024, 576},  {1024, 640},
                                         {1280, 720},  {1280, 800},  {1440, 810},  {1440, 900},
                                         {1680, 945},  {1680, 1050}, {1920, 1080}, {1920, 1200}};
        if (p[8] >= 16)
            return false;
        width = sizes[p[8]][0];
        height = sizes[p[8]][1];
        u32 at = end + 10, limit = u32(data.size());
        if (!stringAt(at, limit, title) || limit - at < 4)
            return false;
        auto count = le16(data.data() + at);
        at += 2;
        if (count > 4096)
            return false;
        for (unsigned i = 0; i < count; ++i) {
            if (at >= limit)
                return false;
            auto argc = data[at++];
            string name;
            if (argc > 32 || !stringAt(at, limit, name) || name.empty())
                return false;
            table.push_back({name, argc});
        }
        if (limit - at != 2 || le16(data.data() + at))
            return false;
        boundary.resize(end);
        for (at = 4; at < end;) {
            boundary[at] = true;
            auto op = data[at++];
            if (op > 0x27)
                return false;
            if (op == 14) {
                if (at >= end)
                    return false;
                at += 1 + data[at];
            } else if (op == 2 || op == 6 || op == 7 || op == 10 || op == 13)
                at += 4;
            else if (op == 1 || op == 3 || op == 11 || op == 15 || op == 17 || op == 21 || op == 23)
                at += 2;
            else if (op == 12 || op == 16 || op == 18 || op == 22 || op == 24)
                ++at;
            if (at > end)
                return false;
        }
        fingerprint = ocha::runtime::fnv1a(data.data(), u32(data.size()));
        return start < end && boundary[start];
    }
};
struct Machine {
    // Nil is the only false value in HCB. Integer zero is truthy.
    struct Nil {
        bool operator==(const Nil &) const = default;
    };
    struct True {
        bool operator==(const True &) const = default;
    };
    struct Literal {
        u32 offset;
        bool operator==(const Literal &) const = default;
    };
    using Value = variant<Nil, True, int32_t, Literal>;
    struct Frame {
        u32 resume = 0;
        size_t base = 0, args = 0, locals = 0;
        bool initialized = false;
    };
    int width = 0, height = 0;
    const Hcb *hcb = nullptr;
    Scene scene;
    Bookmark mark;
    string text, error;
    bool ended = false;
    vector<Choice> choices;
    vector<Value> stack, globals;
    vector<Frame> frames;
    set<u32> printed;
    map<int, string> slots;
    Value result;
    u32 pc = 0, steps = 0;
    bool fail(string msg) {
        if (error.empty())
            error = "HCB +" + to_string(pc) + " " + msg;
        return false;
    }
    static Value boolean(bool b) {
        if (b)
            return True{};
        return Nil{};
    }
    Value pop() {
        const auto &f = frames.back();
        if (stack.size() <= f.base + f.locals) {
            fail("操作数栈为空");
            return Nil{};
        }
        auto v = stack.back();
        stack.pop_back();
        return v;
    }
    bool binary(u8 op) {
        auto b = pop(), a = pop();
        if (!error.empty())
            return false;
        if (op == 32 || op == 33) {
            stack.push_back(
                boolean(op == 32 ? (a.index() && b.index()) : (a.index() || b.index())));
            return true;
        }
        if (op == 34 || op == 35) {
            bool same = a == b;
            if (a.index() == 3 && b.index() == 3) {
                u32 left = get<Literal>(a).offset, right = get<Literal>(b).offset;
                string first, second;
                if (!hcb->stringAt(left, hcb->end, first) ||
                    !hcb->stringAt(right, hcb->end, second))
                    return fail("字符串无效");
                same = first == second;
            }
            stack.push_back(boolean((op == 34) == same));
            return true;
        }
        if (a.index() != 2 || b.index() != 2)
            return fail("未支持的运算类型");
        int64_t x = get<int32_t>(a), y = get<int32_t>(b);
        switch (op) {
        case 26:
            stack.emplace_back(int32_t(x + y));
            break;
        case 27:
            stack.emplace_back(int32_t(x - y));
            break;
        case 28:
            stack.emplace_back(int32_t(x * y));
            break;
        case 29:
        case 30:
            if (!y)
                return fail("除零");
            stack.emplace_back(int32_t(op == 29 ? x / y : x % y));
            break;
        case 31:
            stack.push_back(boolean(y >= 0 && y < 32 && (u32(x) & (1u << y))));
            break;
        case 36:
            stack.push_back(boolean(x > y));
            break;
        case 37:
            stack.push_back(boolean(x >= y));
            break;
        case 38:
            stack.push_back(boolean(x < y));
            break;
        case 39:
            stack.push_back(boolean(x <= y));
            break;
        default:
            return fail("运算无效");
        }
        return true;
    }
    bool invoke(unsigned id, bool &waiting) {
        if (id >= hcb->table.size())
            return fail("系统调用越界");
        auto &sys = hcb->table[id];
        auto &f = frames.back();
        if (stack.size() < f.base + f.locals + sys.arguments)
            return fail("调用参数不足");
        auto first = stack.size() - sys.arguments;
        result = Nil{};
        if (sys.name == "InputGetDown" && sys.arguments == 0) {
            text.clear();
            for (auto &[slot, value] : slots) {
                if (value.empty())
                    continue;
                if (!text.empty())
                    text += '\n';
                text += value;
            }
            if (text.empty())
                return fail("输入等待没有可显示内容");
            waiting = true;
            // The reader resumes only on advance. Supply its confirm event
            // (Enter and the logical click) on that exact input boundary.
            result = int32_t((1 << 7) | (1 << 2));
        } else if ((sys.name == "TextPrint" && sys.arguments == 2) ||
                   (sys.name == "TextClear" && sys.arguments == 1)) {
            auto n = get_if<int32_t>(&stack[first]);
            if (!n || *n < 0 || *n >= 32)
                return fail("文本槽无效");
            if (sys.name == "TextClear")
                slots.erase(*n);
            else {
                auto ptr = get_if<Literal>(&stack[first + 1]);
                if (!ptr)
                    return fail("文本参数类型无效");
                auto addr = ptr->offset;
                if (!hcb->stringAt(addr, hcb->end, slots[*n]))
                    return fail("文本记录不完整");
                result = boolean(printed.insert(ptr->offset).second);
            }
        } else if (sys.name == "ThreadExit" && !sys.arguments)
            ended = true;
        else
            return fail("未支持的系统调用 " + sys.name);
        stack.resize(first);
        return true;
    }
    bool step(int answer = -1) {
        if (ended || answer != -1)
            return false;
        auto &data = hcb->data;
        while (error.empty() && !ended) {
            if (++steps > 500000 || mark.page >= 50000 || stack.size() > 8192 ||
                frames.size() > 128)
                return fail("执行量超限");
            if (pc >= hcb->end || !hcb->boundary[pc])
                return fail("指令地址无效");
            u8 op = data[pc++];
            const u8 *p = data.data() + pc;
            auto &frame = frames.back();
            switch (op) {
            case 0:
                break;
            case 1: {
                if (frame.initialized || p[0] > 127 || p[1] > 127 || frame.base < p[0] ||
                    stack.size() != frame.base)
                    return fail("函数帧无效");
                frame.initialized = true;
                frame.args = p[0];
                frame.locals = p[1];
                pc += 2;
                stack.resize(frame.base + frame.locals);
                break;
            }
            case 2: {
                auto target = le(p);
                if (target >= hcb->end || !hcb->boundary[target] || data[target] != 1 ||
                    stack.size() < frame.base + frame.locals + data[target + 1])
                    return fail("子程序无效");
                frames.push_back({pc + 4, stack.size()});
                pc = target;
                break;
            }
            case 3: {
                pc += 2;
                bool waiting = false;
                if (!invoke(le16(p), waiting))
                    return false;
                if (waiting) {
                    ++mark.page;
                    return true;
                }
                break;
            }
            case 4:
            case 5: {
                result = op == 4 ? Value(Nil{}) : pop();
                if (!error.empty())
                    return false;
                pc = frame.resume;
                stack.resize(frame.base - frame.args);
                frames.pop_back();
                if (frames.empty()) {
                    ended = true;
                    return false;
                }
                break;
            }
            case 6:
            case 7: {
                auto dst = le(p);
                if (dst >= hcb->end || !hcb->boundary[dst])
                    return fail("无效跳转");
                pc = (op == 6 || !pop().index()) ? dst : pc + 4;
                break;
            }
            case 8:
                stack.emplace_back(Nil{});
                break;
            case 9:
                stack.emplace_back(True{});
                break;
            case 10:
                stack.emplace_back(int32_t(le(p)));
                pc += 4;
                break;
            case 11:
                stack.emplace_back(int32_t(int16_t(le16(p))));
                pc += 2;
                break;
            case 12:
                stack.emplace_back(int32_t(int8_t(*p)));
                ++pc;
                break;
            case 14:
                stack.emplace_back(Literal{pc});
                pc += *p + 1;
                break;
            case 15:
            case 21: {
                auto index = le16(p);
                pc += 2;
                if (index >= globals.size())
                    return fail("全局变量越界");
                if (op == 15)
                    stack.push_back(globals[index]);
                else
                    globals[index] = pop();
                break;
            }
            case 16:
            case 22: {
                int offset = int8_t(*p);
                ++pc;
                // -1 is the saved frame. The final argument lives at -2.
                if (offset == -1 || offset < -int(frame.args) - 1 || offset >= int(frame.locals))
                    return fail("局部变量越界");
                auto i = size_t(int(frame.base) + offset + (offset < 0));
                if (op == 16)
                    stack.push_back(stack[i]);
                else
                    stack[i] = pop();
                break;
            }
            case 19:
                if (stack.size() <= frame.base + frame.locals)
                    return fail("缺少栈顶");
                stack.push_back(stack.back());
                break;
            case 20:
                stack.push_back(result);
                result = Nil{};
                break;
            case 25: {
                auto v = pop();
                if (auto num = get_if<int32_t>(&v))
                    *num = int32_t(0u - u32(*num));
                stack.push_back(v);
                break;
            }
            default:
                if (op < 26)
                    return fail("未支持的指令 " + to_string(op));
                if (!binary(op))
                    return false;
            }
        }
        return false;
    }
    bool restore(const Hcb &file, const string &, const Bookmark &saved) {
        if (!saved.page || saved.count || saved.page > 50000)
            return false;
        hcb = &file;
        pc = file.start;
        width = file.width;
        height = file.height;
        globals.resize(file.globals);
        frames.push_back({});
        while (mark.page < saved.page)
            if (!step())
                return false;
        return true;
    }
};
struct Runtime : Reader<Machine, Hcb> {
    Runtime() : Reader("fvp") {}
    int onParse(ocha_session env) {
        stop();
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()) || !lower(entry).ends_with(".hcb"))
            return ocha_index_only(env, "缺少独立的 FVP HCB 入口");
        path = ocha_data_dir(env);
        auto full = path + "/" + entry;
        auto n = fileSize(full);
        if (n > (16u << 20))
            return ocha_index_only(env, "HCB 文件过大");
        arc.data = Entry{full, 0, u32(n)}.read();
        if (!arc.parse())
            return ocha_index_only(env, "无效或未支持的 HCB 头和指令表");
        Machine check;
        if (!check.restore(arc, entry, Bookmark{1}))
            return ocha_index_only(env, check.error.empty() ? "没有输入等待" : check.error.c_str());
        while (check.step()) {
        }
        if (!check.ended || !check.error.empty())
            return ocha_index_only(env, check.error.c_str());
        title = arc.title.empty() ? ocha_get(env, OCHA_FIELD_TITLE) : arc.title;
        ocha_set(env, OCHA_FIELD_RUNTIME, "Favorite HCB");
        return OCHA_READY;
    }
};
} // namespace fvp
