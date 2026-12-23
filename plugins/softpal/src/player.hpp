#pragma once
#include "runtime/reader.hpp"

namespace softpal {
using namespace ocha::playback;

struct Game : Resources {
    Bytes script, points, strings;
    bool load() {
        script = read("script.src");
        points = read("point.dat", 4u << 20);
        strings = read("text.dat");
        if (script.size() < 16 || memcmp(script.data(), "Sv20", 4) || script.size() % 4 ||
            points.size() % 4 || !find("point.dat") || points.size() != find("point.dat")->size ||
            strings.size() < 5)
            return false;
        for (auto bytes : {&script, &points, &strings})
            fingerprint =
                (fingerprint ^ ocha::runtime::fnv1a(bytes->data(), u32(bytes->size()))) * 16777619u;
        return true;
    }
    // POINT.DAT indexes labels from the end of the table. Entries are
    // relative to the beginning of code, unlike the absolute startup PC.
    u32 address(u32 label) const {
        if (!label || label > points.size() / 4)
            return 0;
        u32 offset = le(points.data() + points.size() - 4 * label);
        return offset < script.size() - 12 && offset % 4 == 0 ? offset + 12 : 0;
    }
    bool line(u32 offset, string &out) const {
        if (offset == 0xfffffff) {
            out.clear();
            return true;
        }
        if (offset > strings.size() - 5)
            return false;
        auto p = (const char *)strings.data() + offset + 4;
        auto end = (const char *)memchr(p, 0, min<size_t>(strings.size() - offset - 4, 8192));
        if (!end)
            return false;
        out = utf8(string_view(p, end - p));
        return out.find("\xef\xbf\xbd") == string::npos;
    }
};
struct Machine {
    static constexpr int width = 800, height = 600;
    const Game *game = nullptr;
    Scene scene;
    Bookmark mark;
    vector<Choice> choices;
    string text, error;
    bool ended = false, collecting = false;
    u32 pc = 0, work = 0;
    vector<u32> stack, returns;
    unordered_map<unsigned, u32> vars;
    bool fail(const string &detail) {
        if (error.empty())
            error = "Softpal @" + to_string(pc) + " " + detail;
        return false;
    }
    u32 fetch() {
        if (pc < 12 || pc % 4 || pc > game->script.size() - 4) {
            fail("字节码地址越界");
            return 0;
        }
        u32 v = le(game->script.data() + pc);
        pc += 4;
        return v;
    }
    u32 value(u32 arg) {
        u32 tag = arg >> 28;
        if (!tag || tag >= 10)
            return arg;
        if (tag == 4)
            return vars[arg & 65535];
        if (tag == 3 && (arg & 65535) < stack.size())
            return stack[arg & 65535];
        fail("无效的读取操作数");
        return 0;
    }
    bool assign(u32 dst, u32 val) {
        if ((dst >> 28) == 4)
            vars[dst & 65535] = val;
        else if ((dst >> 28) == 3 && (dst & 65535) < stack.size())
            stack[dst & 65535] = val;
        else
            return fail("无效的写入操作数");
        return true;
    }
    bool binary(u32 op) {
        u32 dst = fetch(), b = value(fetch()), a = op == 1 ? 0 : value(dst);
        int64_t x = int32_t(a), y = int32_t(b);
        switch (op) {
        case 1:
            a = b;
            break;
        case 2:
            a += b;
            break;
        case 3:
            a -= b;
            break;
        case 4:
            a *= b;
            break;
        case 5:
        case 26:
            if (!b)
                return fail("除零");
            a = u32(op == 5 ? x / y : x % y);
            break;
        case 6:
            a &= b;
            break;
        case 7:
            a |= b;
            break;
        case 8:
            a ^= b;
            break;
        case 12:
            a = x == y;
            break;
        case 13:
            a = x != y;
            break;
        case 14:
            a = x <= y;
            break;
        case 15:
            a = x >= y;
            break;
        case 16:
            a = x < y;
            break;
        case 17:
            a = x > y;
            break;
        case 18:
            a = x || y;
            break;
        case 19:
            a = x && y;
            break;
        case 27:
            a <<= (b & 31);
            break;
        case 28:
            a = u32(x >> (b & 31));
            break;
        default:
            return fail("未知运算");
        }
        return assign(dst, a);
    }
    u32 pop() {
        if (stack.empty()) {
            fail("参数栈为空");
            return 0;
        }
        u32 v = stack.back();
        stack.pop_back();
        return v;
    }
    bool step(int answer = -1) {
        if (ended)
            return false;
        if (!choices.empty()) {
            if (answer < 0 || size_t(answer) >= choices.size() || mark.count >= mark.answers.size())
                return fail("选择越界");
            mark.answers[mark.count++] = u8(answer);
            pc = u32(choices[answer].result);
            choices.clear();
        } else if (answer != -1)
            return false;
        while (error.empty()) {
            if (++work > 400000 || stack.size() > 4096 || returns.size() > 128 ||
                mark.page >= 50000)
                return fail("超过执行上限");
            auto word = fetch();
            if (word >> 16 != 1)
                return fail("指令前缀错误");
            u32 op = word & 65535;
            if ((op >= 1 && op <= 8) || (op >= 12 && op <= 19) || (op >= 26 && op <= 28)) {
                if (!binary(op))
                    return false;
            } else if (op >= 9 && op <= 11) {
                u32 label = fetch();
                if (op == 9)
                    label = value(label);
                if (op == 10 && value(fetch()))
                    continue;
                if (op == 11)
                    returns.push_back(pc);
                pc = game->address(label);
            } else if (op == 20 || op == 29) {
                auto &slot = vars[fetch() & 65535];
                slot = op == 20 ? !slot : 0u - slot;
            } else if (op == 21) {
                if (collecting)
                    return fail("未结束的选单");
                ended = true;
                return false;
            } else if (op == 22)
                continue;
            else if (op == 24) {
                if (returns.empty())
                    return fail("返回栈为空");
                pc = returns.back();
                returns.pop_back();
            } else if (op == 30) {
                if (!assign(fetch(), pop()))
                    return false;
            } else if (op == 31)
                stack.push_back(value(fetch()));
            else {
                // Native extcall encodes category and method in one word.
                // Primary aliases below are for the standard Sv20 table.
                u32 method = 0, dst = 0;
                if (op == 23) {
                    method = fetch();
                    dst = fetch();
                } else if (op == 178)
                    method = 0x20002;
                else if (op >= 97 && op <= 100)
                    method = 0x60000 + op - 96;
                else
                    return fail("未支持的指令 " + to_string(op));
                if (!error.empty() || dst > 65535)
                    return fail("返回变量越界");
                if (op == 23)
                    vars[dst] = 1;
                if (method == 0x20002) {
                    if (collecting || stack.size() < 4)
                        return fail("对话参数不完整");
                    auto voice = pop(), who = pop(), line = pop();
                    pop();
                    string name, message;
                    if (voice && voice != 0xfffffff)
                        return fail("暂未支持语音编号 " + to_string(voice));
                    if (!game->line(who, name) || !game->line(line, message) || message.empty())
                        return fail("Text.dat 记录无效");
                    text = name.empty() ? message : name + "\n" + message;
                    ++mark.page;
                    return true;
                } else if (method == 0x60001) {
                    if (collecting)
                        return fail("嵌套选单");
                    collecting = true;
                    if (!pop())
                        text.clear();
                } else if (method == 0x60002) {
                    if (!collecting || stack.size() < 6 || choices.size() >= 16)
                        return fail("选项参数无效");
                    u32 message = pop(), label = pop(), x = pop(), y = pop(), flags = pop();
                    pop();
                    if (!(flags & 1))
                        continue;
                    auto target = game->address(label);
                    string name;
                    if (!target || !game->line(message, name) || name.empty())
                        return fail("选项标签或目标无效");
                    choices.push_back({name, int(target), float(int32_t(x)), float(int32_t(y))});
                } else if (method == 0x60003) {
                    if (!collecting || choices.empty())
                        return fail("缺少选项");
                    collecting = false;
                    ++mark.page;
                    return true;
                } else if (method == 0x60004) {
                    collecting = false;
                    choices.clear();
                } else
                    return fail("未支持的扩展调用 " + to_string(method));
            }
        }
        return false;
    }
    bool restore(const Game &arc, const string &, const Bookmark &saved) {
        if (!saved.page || saved.page > 50000 || saved.count > saved.answers.size())
            return false;
        game = &arc;
        pc = le(game->script.data() + 8);
        while (mark.page < saved.page) {
            int pick = -1;
            if (!choices.empty()) {
                if (mark.count >= saved.count)
                    return false;
                pick = saved.answers[mark.count];
            }
            if (!step(pick))
                return false;
        }
        return mark.count == saved.count;
    }
    // Reject the whole game if a reachable option would run an unsupported
    // command. Branch states share only immutable input bytes.
    bool validate(u32 &remaining, u32 &instructions) {
        while (!ended) {
            if (!remaining || !instructions || vars.size() > 8192)
                return fail("分支检查超限");
            --remaining;
            if (choices.empty()) {
                auto before = work;
                bool yielded = step();
                if (work - before > instructions)
                    return fail("脚本检查超限");
                instructions -= work - before;
                if (!yielded)
                    return ended && error.empty();
            } else {
                if (mark.count >= 64)
                    return fail("选项深度超限");
                for (size_t i = 0; i < choices.size(); ++i) {
                    Machine child = *this;
                    if (!child.step(int(i)) && !child.ended)
                        return fail(child.error);
                    if (child.work - work > instructions)
                        return fail("分支检查超限");
                    instructions -= child.work - work;
                    if (!child.validate(remaining, instructions))
                        return fail(child.error);
                }
                return true;
            }
        }
        return true;
    }
};
struct Runtime : Reader<Machine, Game> {
    Runtime() : Reader("softpal") {}
    int onParse(ocha_session env) {
        stop();
        string source = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(source.c_str()) || !lower(source).ends_with(".src"))
            return ocha_index_only(
                env, "VAFS 只有资源，运行需要 Sv20 Script.src、Point.dat 和 Text.dat");
        path = ocha_data_dir(env);
        auto root = source.substr(0, source.rfind('/') + 1);
        for (auto ext : {".dat", ".src"}) {
            auto list = ocha_list_files(env, ext);
            char name[1025];
            while (ocha_next_path(&list, name, sizeof(name)) > 0) {
                if (!ocha_valid_path(name) || !string_view(name).starts_with(root))
                    continue;
                auto key = resourceName(name + root.size());
                if (key != "script.src" && key != "point.dat" && key != "text.dat")
                    continue;
                string full = path + "/" + name;
                auto n = fileSize(full);
                if (n <= 32u << 20)
                    arc.files[key] = {full, 0, u32(n)};
            }
        }
        if (!arc.load())
            return ocha_index_only(env, "缺少或损坏的 Sv20 脚本、文本或跳转表");
        entry = "script.src";
        Machine check;
        u32 nodes = 50000, ops = 1500000;
        if (!check.restore(arc, entry, Bookmark{1}) || !check.validate(nodes, ops))
            return ocha_index_only(env,
                                   check.error.empty() ? "未到达文本或选项" : check.error.c_str());
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "Softpal Sv20");
        return OCHA_READY;
    }
};
} // namespace softpal
