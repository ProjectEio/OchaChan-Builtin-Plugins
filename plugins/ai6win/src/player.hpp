#pragma once
#include "runtime/reader.hpp"
#include <variant>

namespace ai6win {
using namespace ocha::playback;

// The checkpoint directory is little endian. Instruction operands and
// addresses in the code section are big endian, relative to its first byte.
struct Script {
    Bytes code;
    vector<bool> boundary;
    bool parse(Bytes bytes) {
        if (bytes.size() < 5 || le(bytes.data()) > (bytes.size() - 5) / 4)
            return false;
        auto base = 4 + 4 * le(bytes.data());
        code.assign(bytes.begin() + base, bytes.end());
        boundary.resize(code.size());
        for (size_t pc = 0; pc < code.size();) {
            boundary[pc] = true;
            auto op = code[pc++];
            if (op == 10 || op == 11 || op == 0x33) {
                size_t start = pc;
                while (pc < code.size() && code[pc])
                    ++pc;
                if (pc - start > 8192)
                    return false;
                ++pc;
            } else if ((op >= 0x14 && op <= 0x16) || op == 0x19 || op == 0x1a || op == 0x32)
                pc += 4;
            else if (op == 0x1b)
                ++pc;
            else if ((op > 0x1d && op < 0x32) || (op > 0x43 && op < 0xfa))
                return false;
            if (pc > code.size())
                return false;
        }
        return true;
    }
    u32 operand(size_t pos) const {
        return u32(code[pos]) << 24 | u32(code[pos + 1]) << 16 | u32(code[pos + 2]) << 8 |
               code[pos + 3];
    }
};

struct Machine {
    static constexpr int width = 800, height = 600;
    using Value = variant<u32, string_view>;
    struct Cursor {
        const Script *file = nullptr;
        size_t pc = 0;
    };
    struct Procedure {
        Cursor at;
        u32 argc;
    };
    struct Frame {
        Cursor at;
        vector<Value> args;
    };
    Scene scene;
    vector<Choice> choices;
    Bookmark mark;
    string text, error;
    bool ended = false;
    const Resources *files = nullptr;
    map<string, Script> modules;
    Cursor cur;
    vector<Value> stack;
    vector<Frame> calls;
    map<u32, Procedure> libs;
    map<u32, Value> globals;
    size_t loaded = 0, budget = 0;

    bool fail(string reason) {
        if (error.empty())
            error = "AI6WIN MES +" + to_string(cur.pc) + " " + reason;
        return false;
    }
    bool enter(const string &name, bool call) {
        if (!ocha_valid_path(name.c_str()) || !(name.ends_with(".mes") || name.ends_with(".lib")))
            return fail("脚本路径无效");
        auto [it, fresh] = modules.try_emplace(name);
        if (fresh) {
            auto bytes = files->read(name, 16u << 20);
            loaded += bytes.size();
            if (loaded > (48u << 20) || modules.size() > 512 || !it->second.parse(std::move(bytes)))
                return fail("缺少或损坏的脚本 " + name);
        }
        if (call)
            calls.push_back({cur, {}});
        else
            calls.clear();
        cur = {&it->second, 0};
        return true;
    }
    Value pop() {
        if (stack.empty()) {
            fail("操作数栈下溢");
            return u32(0);
        }
        auto v = stack.back();
        stack.pop_back();
        return v;
    }
    u32 number() {
        auto v = pop();
        if (auto n = get_if<u32>(&v))
            return *n;
        fail("需要数值");
        return 0;
    }
    string filename() {
        auto v = pop();
        if (auto s = get_if<string_view>(&v))
            return resourceName(utf8(*s));
        fail("需要文件名");
        return {};
    }
    bool calc(int op) {
        auto b = pop(), a = pop();
        if (op == 0x42 || op == 0x43) {
            stack.push_back(u32((a == b) == (op == 0x42)));
            return true;
        }
        if (a.index() || b.index())
            return fail("非数值运算");
        u32 x = get<u32>(a), y = get<u32>(b), v;
        int64_t i = int32_t(x), j = int32_t(y);
        switch (op) {
        case 0x34:
            v = x + y;
            break;
        case 0x35:
            v = x - y;
            break;
        case 0x36:
            v = x * y;
            break;
        case 0x37:
        case 0x38:
            if (!j)
                return fail("除零");
            v = u32(op == 0x37 ? i / j : i % j);
            break;
        case 0x3a:
            v = x && y;
            break;
        case 0x3b:
            v = x || y;
            break;
        case 0x3c:
            v = x & y;
            break;
        case 0x3d:
            v = x | y;
            break;
        case 0x3e:
            v = i < j;
            break;
        case 0x3f:
            v = i > j;
            break;
        case 0x40:
            v = i <= j;
            break;
        case 0x41:
            v = i >= j;
            break;
        default:
            return fail("未实现的运算 " + to_string(op));
        }
        stack.push_back(v);
        return true;
    }
    bool step(int answer = -1) {
        if (ended || answer != -1)
            return false;
        text.clear();
        scene.voice.clear();
        scene.effect.clear();
        scene.stopEffect = false;
        while (error.empty()) {
            if (++budget > 500000 || stack.size() > 4096 || calls.size() > 64 ||
                text.size() > 32768 || mark.page >= 50000)
                return fail("执行量超限");
            auto &s = *cur.file;
            if (cur.pc >= s.code.size() || !s.boundary[cur.pc])
                return fail("无效指令地址");
            auto op = s.code[cur.pc++];
            if (op < 2) {
                if (calls.empty()) {
                    ended = true;
                    return false;
                }
                cur = calls.back().at;
                calls.pop_back();
            } else if (op == 10 || op == 11 || op == 0x33) {
                string_view raw(reinterpret_cast<const char *>(s.code.data() + cur.pc));
                cur.pc += raw.size() + 1;
                if (op == 0x33)
                    stack.emplace_back(raw);
                else
                    text += utf8(raw);
            } else if (op == 0x1b) {
                auto effect = s.code[cur.pc++];
                if (!effect)
                    text += '\n';
                else if (effect == 1)
                    text.clear();
                else
                    return fail("不支持的文本控制");
            } else if ((op >= 2 && op <= 6) || (op >= 12 && op <= 16)) {
                bool store = op >= 12;
                int bank = store ? op - 10 : op;
                auto idx = number();
                if (idx >= 65536)
                    return fail("变量越界");
                if (bank == 6 && (calls.empty() || idx >= calls.back().args.size()))
                    return fail("参数越界");
                auto &slot = bank == 6 ? calls.back().args[idx] : globals[bank * 65536 + idx];
                if (!store)
                    stack.push_back(slot);
                else if (bank <= 3)
                    slot = number() & (bank == 2 ? 255u : 65535u);
                else
                    slot = pop();
            } else if ((op >= 0x14 && op <= 0x16) || op == 0x19 || op == 0x32) {
                auto operand = s.operand(cur.pc);
                cur.pc += 4;
                if (op == 0x32)
                    stack.push_back(operand);
                else if (op == 0x19)
                    globals[4 * 65536 + 48] = operand;
                else {
                    if (operand >= s.boundary.size() || !s.boundary[operand])
                        return fail("跳转目标无效");
                    if (op == 0x16) {
                        auto id = number(), argc = number();
                        if (id >= 4096 || argc > 64)
                            return fail("过程定义无效");
                        libs[id] = {cur, argc};
                    }
                    if (op != 0x14 || !number())
                        cur.pc = operand;
                }
            } else if (op == 0x17) {
                auto id = number();
                if (!libs.count(id))
                    return fail("未定义的过程");
                auto fn = libs.at(id);
                calls.push_back({cur, {}});
                for (u32 i = 0; i < fn.argc; ++i)
                    calls.back().args.push_back(pop());
                cur = fn.at;
            } else if (op == 0x18) {
                auto fn = number(), sub = number();
                if (fn == 27 && sub == 1 && number() == 256) {
                    if (text.empty() || !error.empty())
                        return fail("等待输入前缺少文本");
                    stack.emplace_back(u32(1));
                    ++mark.page;
                    return true;
                } else if (fn == 22 && sub <= 2) {
                    if (!enter(filename(), sub != 0))
                        return false;
                } else if (fn == 11 && !sub)
                    text += to_string(int32_t(number()));
                else if (fn >= 15 && fn <= 17 && (sub == 1 || sub == 2 || (sub == 5 && fn != 16))) {
                    string asset = sub == 2 ? "" : filename();
                    if (number() != 0)
                        return fail("未支持的音轨");
                    if (sub != 2 && (!files->find(asset) ||
                                     !(asset.ends_with(".wav") || asset.ends_with(".ogg"))))
                        return fail("未支持或缺少音频 " + asset);
                    if (!asset.empty()) {
                        // Track takes a stem. Do not let an identically named
                        // Ogg file replace an explicit WAV request.
                        bool wav = asset.ends_with(".wav");
                        asset.resize(asset.size() - 4);
                        if (asset.empty() || (wav && files->find(asset + ".ogg")))
                            return fail("音频文件名为空或有歧义");
                    }
                    if (fn == 15)
                        scene.music = asset;
                    if (fn == 16) {
                        scene.effect = asset;
                        scene.stopEffect = sub == 2;
                    }
                    if (fn == 17)
                        scene.voice = asset;
                } else
                    return fail("未支持的系统调用 " + to_string(fn) + "/" + to_string(sub));
            } else if (op >= 0x34 && op <= 0x43) {
                if (!calc(op))
                    return false;
            } else if (op == 0xfe || op == 0xff) {
                for (int i = 0; i < (op == 0xfe ? 3 : 1); ++i)
                    pop();
            } else if (op != 0x1c && op != 0x1d && !(op >= 0xfa && op <= 0xfd))
                return fail("未支持的指令 " + to_string(op));
        }
        return false;
    }
    bool restore(const Resources &arc, const string &name, const Bookmark &saved) {
        files = &arc;
        if (!saved.page || saved.count || saved.page > 50000 || !enter(name, false))
            return false;
        while (mark.page < saved.page)
            if (!step())
                return false;
        return true;
    }
};

inline string startup(const string &ini) {
    auto strip = [](string s) {
        auto a = s.find_first_not_of(" \t\r");
        if (a == string::npos)
            return string();
        s = s.substr(a, s.find_last_not_of(" \t\r") - a + 1);
        if (s.size() > 1 && s.front() == '"' && s.back() == '"')
            s = s.substr(1, s.size() - 2);
        return lower(s);
    };
    string group, result;
    for (size_t i = 0; i < ini.size();) {
        auto e = ini.find('\n', i);
        auto line = strip(ini.substr(i, e - i));
        i = e == string::npos ? ini.size() : e + 1;
        if (line.starts_with("[")) {
            group = line;
            continue;
        }
        if (group != "[script]" && group != "[system]" && group != "[mes]" && group != "[main]" &&
            group != "[ai6win]")
            continue;
        auto eq = line.find('=');
        if (eq == string::npos)
            continue;
        string key = strip(line.substr(0, eq));
        if (key == "start" || key == "startmes" || key == "startup" || key == "startscript")
            result = resourceName(strip(line.substr(eq + 1)));
    }
    return result;
}
struct Runtime : Reader<Machine> {
    Runtime() : Reader("ai6win") {}
    int onParse(ocha_session env) {
        stop();
        string config = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(config.c_str()) || !lower(config).ends_with(".ini"))
            return ocha_index_only(env, "AI6WIN ARC 尚不能运行，需要独立 MES 和 AI6WIN.INI");
        path = ocha_data_dir(env);
        string root = config.substr(0, config.rfind('/') + 1);
        for (auto ext : {".ini", ".mes", ".lib", ".wav", ".ogg"}) {
            auto list = ocha_list_files(env, ext);
            char item[1025];
            while (ocha_next_path(&list, item, sizeof(item)) > 0) {
                if (!ocha_valid_path(item) || !string_view(item).starts_with(root))
                    continue;
                string full = path + "/" + item;
                auto n = fileSize(full);
                if (n && n <= 32u << 20 &&
                    !arc.files.emplace(resourceName(item + root.size()), Entry{full, 0, u32(n)})
                         .second)
                    return ocha_index_only(env, "AI6WIN 文件名重复");
            }
        }
        entry = startup(arc.config(config.substr(root.size())));
        if (entry.empty())
            return ocha_index_only(env, "AI6WIN.INI 缺少启动脚本");
        Machine vm;
        if (!vm.restore(arc, entry, Bookmark{1}))
            return ocha_index_only(env, vm.error.empty() ? "启动脚本未等待输入" : vm.error.c_str());
        while (vm.step()) {
        }
        if (!vm.ended || !vm.error.empty())
            return ocha_index_only(env, vm.error.c_str());
        for (auto &[name, file] : vm.modules)
            arc.fingerprint =
                (arc.fingerprint ^ ocha::runtime::fnv1a(file.code.data(), u32(file.code.size()))) *
                16777619u;
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "AI6WIN MES");
        return OCHA_READY;
    }
};
} // namespace ai6win
