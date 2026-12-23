#pragma once
#include "runtime/reader.hpp"
#include "package.hpp"

namespace escude {
using namespace ocha::playback;

// ESCR1_00, 32-bit operands. The common VM and the MES/TLK/MENU/SELECT
// command family follow lifegpc/msg-tool, src/scripts/escude/{script,ops/panicon}.rs.
// Branch offsets count bytes from the first instruction, not from the file.
struct Ins {
    u8 op;
    u32 arg;
};
struct Program : Resources {
    vector<Ins> code;
    vector<string> strings, names;
    static bool line(string_view raw, string &out) {
        if (raw.size() > 4096)
            return false;
        // Escu:de stores frequent hiragana as single-byte CP932 kana.
        static constexpr string_view kana =
            "！？　。「」、…をぁぃぅぇぉゃゅょっーあいうえおかきくけこさしすせそたちつてとなにぬね"
            "のはひふへほまみむめもやゆよらりるれろわん゛゜";
        for (size_t p = 0; p < raw.size();) {
            u8 b = raw[p];
            if (raw.substr(p, 3) == "<r>" || raw.substr(p, 2) == "\\n") {
                p += b == '<' ? 3 : 2;
                out += '\n';
            } else if (b == 0x21 || b == 0x3f || (b >= 0xa0 && b <= 0xdf)) {
                size_t k = (b == 0x21 ? 0 : b == 0x3f ? 1 : b - 0xa0 + 2) * 3;
                if (k + 3 > kana.size())
                    return false;
                out += kana.substr(k, 3);
                ++p;
                if ((b == 0xde || b == 0xdf) && out.size() >= 6) {
                    auto prev = out.size() - 6;
                    auto v = string_view(out).substr(prev, 3);
                    constexpr string_view from = "かきくけこさしすせそたちつてとはひふへほう";
                    constexpr string_view voiced = "がぎぐげござじずぜぞだぢづでどばびぶべぼゔ";
                    constexpr string_view semi = "ぱぴぷぺぽ";
                    auto i = from.find(v);
                    if (i != string::npos && b == 0xde)
                        out.replace(prev, 6, voiced.substr(i, 3));
                    else if (i >= 45 && i < 60 && b == 0xdf)
                        out.replace(prev, 6, semi.substr(i - 45, 3));
                }
            } else {
                if (b < 0x20 || b == 0x7f || b == '<' || raw.substr(p, 2) == "%{")
                    return false;
                size_t n = b < 128 ? 1 : 2;
                out += utf8(raw.substr(p, n));
                p += n;
            }
        }
        return out.find("\xef\xbf\xbd") == string::npos;
    }
    bool cast(const Bytes &b) {
        if (b.size() < 16 || memcmp(b.data(), "LIST", 4) || le(&b[4]) != b.size() - 8)
            return false;
        for (size_t p = 8; p < b.size();) {
            if (b.size() - p < 8)
                return false;
            u32 id = le(&b[p]), size = le(&b[p + 4]);
            p += 8;
            if (size > b.size() - p)
                return false;
            if (id == 1) {
                if (!names.empty() || !size || size % 100 || size > 409600)
                    return false;
                for (u32 i = 0; i < size; i += 100) {
                    string_view s(reinterpret_cast<const char *>(&b[p + i]), 64);
                    s = s.substr(0, s.find('\0'));
                    while (s.ends_with(' '))
                        s.remove_suffix(1);
                    auto label = utf8(s);
                    if (label.find("\xef\xbf\xbd") != string::npos ||
                        label.find("%{") != string::npos)
                        return false;
                    names.push_back(std::move(label));
                }
            }
            p += size;
        }
        fingerprint ^= ocha::runtime::fnv1a(b.data(), u32(b.size()));
        return !names.empty();
    }
    bool parse(const Bytes &b) {
        if (b.size() < 21 || memcmp(b.data(), "ESCR1_00", 8))
            return false;
        u32 n = le(&b[8]);
        if (!n || n > 100000 || 20 + 4 * n > b.size())
            return false;
        size_t base = 16 + 4 * n, end = base + le(&b[base - 4]);
        if (end + 4 > b.size() || le(&b[end]) != b.size() - end - 4)
            return false;
        size_t p = end + 4;
        for (u32 i = 0; i < n; i++) {
            if (p >= b.size() || le(&b[12 + 4 * i]) != p - end - 4)
                return false;
            string_view s(reinterpret_cast<const char *>(&b[p]), b.size() - p);
            auto len = s.find('\0');
            if (len == string::npos || !line(s.substr(0, len), strings.emplace_back()))
                return false;
            p += len + 1;
        }
        if (p != b.size())
            return false;
        unordered_map<u32, u32> labels;
        for (p = base; p < end;) {
            if (code.size() >= 150000)
                return false;
            labels.emplace(u32(p - base), u32(code.size()));
            u8 op = b[p++];
            u32 arg = 0;
            if (op > 0x21 && (op < 0x2a || op > 0x2d))
                return false;
            if ((op >= 1 && op <= 3) || op == 5 || op == 7 || op == 0x21 || op == 0x2b) {
                if (end - p < 4)
                    return false;
                arg = le(&b[p]);
                p += 4;
                if ((op == 7 && arg >= n) || (op == 0x2b && arg != 1))
                    return false;
            }
            code.push_back({op, arg});
        }
        for (auto &r : code)
            if (r.op >= 1 && r.op <= 3) {
                auto it = labels.find(r.arg);
                if (it == labels.end())
                    return false;
                r.arg = it->second;
            }
        fingerprint = ocha::runtime::fnv1a(b.data(), u32(b.size()));
        return !code.empty();
    }
};
struct Machine {
    static constexpr int width = 800, height = 600;
    Scene scene;
    Bookmark mark;
    vector<Choice> choices, menu;
    string text;
    bool ended = false;
    const Program *game = nullptr;
    vector<u32> calls;
    struct Value {
        u32 data;
        bool str;
    };
    vector<Value> stack;
    map<u32, u32> vars, flags;
    // The 32-bit SELECT command family exposes a zero-based result in
    // scenario variable 131. Only the contiguous menu form is supported.
    static constexpr u32 selectionVariable = 131;
    u32 pc = 0, speaker = 0;
    bool take(u32 &v, bool str = false) {
        if (stack.empty() || stack.back().str != str)
            return false;
        v = stack.back().data;
        stack.pop_back();
        return true;
    }
    bool run(int pick, u32 &budget) {
        if (!game || ended || mark.page >= 50000)
            return false;
        if (choices.empty()) {
            if (pick != -1)
                return false;
        } else {
            if (pick < 0 || size_t(pick) >= choices.size() || mark.count >= mark.answers.size())
                return false;
            mark.answers[mark.count++] = u8(pick);
            vars[selectionVariable] = u32(choices[pick].result);
            choices.clear();
        }
        while (pc < game->code.size() && budget) {
            --budget;
            auto [op, arg] = game->code[pc++];
            u32 a = 0, b = 0, c = 0;
            if (stack.size() > 256 || calls.size() > 64 || vars.size() + flags.size() > 4096)
                return false;
            switch (op) {
            case 0:
                ended = menu.empty() && !speaker && calls.empty();
                return false;
            case 1:
                pc = arg;
                break;
            case 2:
                if (!take(a))
                    return false;
                if (!a)
                    pc = arg;
                break;
            case 3:
                calls.push_back(pc);
                pc = arg;
                break;
            case 4:
                if (calls.empty()) {
                    ended = pc + 1 == game->code.size() && !game->code[pc].op && menu.empty() &&
                            !speaker;
                    return false;
                }
                pc = calls.back();
                calls.pop_back();
                break;
            case 5:
            case 7:
                stack.push_back({arg, op == 7});
                break;
            case 6:
                if (stack.empty())
                    return false;
                stack.pop_back();
                break;
            case 8:
            case 10:
                if (!take(b) || !take(a))
                    return false;
                if (op == 8)
                    vars[a] = b;
                else
                    flags[a] = bool(b);
                stack.push_back({b, false});
                break;
            case 9:
            case 11:
                if (!take(a) || (op == 9 && !vars.contains(a)))
                    return false;
                stack.push_back({op == 9 ? vars[a] : flags[a], false});
                break;
            case 12:
            case 18:
            case 30:
                if (!take(a))
                    return false;
                stack.push_back({op == 12 ? 0u - a : op == 18 ? ~a : u32(!a), false});
                break;
            case 33:
                break; // source line marker
            case 0x2b:
                if (speaker || !take(a) || (a && a >= game->names.size()))
                    return false;
                speaker = a;
                break;
            case 0x2a:
                if (!menu.empty() || !take(a, true) || game->strings[a].empty())
                    return false;
                text = speaker ? game->names[speaker] : "";
                if (!text.empty())
                    text += '\n';
                text += game->strings[a];
                speaker = 0;
                ++mark.page;
                return true;
            case 0x2c:
                if (!take(c) || !take(b, true) || !take(a) || a != menu.size() || c != 1 ||
                    menu.size() >= 12 || game->strings[b].empty())
                    return false;
                menu.push_back({game->strings[b], int(a)});
                break;
            case 0x2d:
                if (!take(a) || !take(b) || a || b || menu.empty() || speaker ||
                    mark.count == mark.answers.size())
                    return false;
                choices.swap(menu);
                ++mark.page;
                return true;
            default: {
                if (!take(b) || !take(a))
                    return false;
                auto x = int32_t(a), y = int32_t(b);
                switch (op) {
                case 13:
                    c = a + b;
                    break;
                case 14:
                    c = a - b;
                    break;
                case 15:
                    c = a * b;
                    break;
                case 16:
                case 17:
                    if (!b || (x == INT32_MIN && y == -1))
                        return false;
                    c = u32(op == 16 ? x / y : x % y);
                    break;
                case 19:
                    c = a & b;
                    break;
                case 20:
                    c = a | b;
                    break;
                case 21:
                    c = a ^ b;
                    break;
                case 22:
                case 23:
                    if (b >= 32)
                        return false;
                    c = op == 22 ? u32(x >> b) : a << b;
                    break;
                case 24:
                    c = x == y;
                    break;
                case 25:
                    c = x != y;
                    break;
                case 26:
                    c = x > y;
                    break;
                case 27:
                    c = x >= y;
                    break;
                case 28:
                    c = x < y;
                    break;
                case 29:
                    c = x <= y;
                    break;
                case 31:
                    c = a && b;
                    break;
                case 32:
                    c = a || b;
                    break;
                default:
                    return false;
                }
                stack.push_back({c, false});
            }
            }
        }
        return false;
    }
    bool step(int pick = -1) {
        u32 limit = 250000;
        return run(pick, limit);
    }
    bool restore(const Program &p, const string &, const Bookmark &s) {
        if (!s.page || s.page > 50000 || s.count > s.answers.size())
            return false;
        game = &p;
        u32 total = 250000;
        while (mark.page < s.page) {
            if (!choices.empty() && mark.count >= s.count)
                return false;
            if (!run(choices.empty() ? -1 : s.answers[mark.count], total))
                return false;
        }
        return mark.count == s.count;
    }
    // Validate every reachable menu arm, including branches taken only after a load.
    bool validate(const Program &p) {
        game = &p;
        u32 budget = 250000, forks = 0;
        vector<pair<Machine, int>> pending;
        int pick = -1;
        for (;;) {
            if (!run(pick, budget)) {
                if (!ended || !mark.page)
                    return false;
                if (pending.empty())
                    return true;
                *this = std::move(pending.back().first);
                pick = pending.back().second;
                pending.pop_back();
                continue;
            }
            pick = choices.empty() ? -1 : 0;
            for (size_t i = 1; i < choices.size(); ++i) {
                if (++forks > 1024 || pending.size() >= 64)
                    return false;
                pending.emplace_back(*this, int(i));
            }
        }
    }
};

struct Runtime : Reader<Machine, Program> {
    Runtime() : Reader("escude") {}
    int onParse(ocha_session env) {
        stop();
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        path = ocha_data_dir(env);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        auto base = entry.substr(0, entry.rfind('/') + 1);
        Entry main{}, cast{};
        auto accept = [&](string name, Entry item) {
            name = resourceName(name);
            if (name == "enum_scr.bin" || name.ends_with("/enum_scr.bin")) {
                if (cast.size || !item.size || item.size > 4u << 20)
                    return false;
                cast = item;
            } else if (name.ends_with(".bin")) {
                Entry h = item;
                h.size = min(item.size, 8u);
                auto sig = h.read();
                if (sig.size() != 8)
                    return false;
                if (!memcmp(sig.data(), "@code:__", 8) || !memcmp(sig.data(), "acp\0", 4) ||
                    (!memcmp(sig.data(), "ESCR", 4) && memcmp(sig.data(), "ESCR1_00", 8)))
                    return false;
                if (!memcmp(sig.data(), "ESCR1_00", 8)) {
                    if (main.size || item.size > 8u << 20)
                        return false;
                    main = item;
                }
            }
            return true;
        };
        string file = path + "/" + entry;
        auto head = Entry{file, 0, 8}.read();
        if (head.size() != 8)
            return ocha_index_only(env, "Escu:de 场景头不完整");
        if (!memcmp(head.data(), "ESC-ARC", 7)) {
            ocha::pack::MountedPack pack;
            if (!ocha::pack::mountArchive<ocha::pack::mountEscude>(file.c_str(), pack) ||
                pack.entries.size() > 4096)
                return ocha_index_only(env, "ESC-ARC 目录无效或过大");
            u64 prev = 0;
            for (auto &e : pack.entries) {
                if (e.offset < prev || e.offset + e.size > UINT32_MAX ||
                    !accept(e.name, {file, u32(e.offset), u32(e.size)}))
                    return ocha_index_only(env, "需要唯一且未压缩的 ESCR1_00 场景");
                prev = e.offset + e.size;
            }
        } else if (!memcmp(head.data(), "ESCR1_00", 8)) {
            auto list = ocha_list_files(env, ".bin");
            char f[1025];
            while (ocha_next_path(&list, f, sizeof(f)) > 0) {
                string name = f;
                if (name.substr(0, name.rfind('/') + 1) != base)
                    continue;
                if (!ocha_valid_path(f))
                    return OCHA_API_ERROR;
                auto source = path + "/" + f;
                auto size = fileSize(source);
                if (size > UINT32_MAX || !accept(name, {source, 0, u32(size)}))
                    return ocha_index_only(env, "Escu:de 同目录存在多个入口或不支持的场景格式");
            }
        } else
            return ocha_index_only(env, "本版本支持 ESCR1_00 原始剧本和单剧本 ESC-ARC");
        if (!arc.parse(main.read()))
            return ocha_index_only(env, "ESCR1_00 的指令、跳转边界或字符串表不受支持");
        if (cast.size && !arc.cast(cast.read()))
            return ocha_index_only(env, "enum_scr.bin 人物表无效");
        if (!Machine{}.validate(arc))
            return ocha_index_only(env, "ESCR1_00 存在不可执行的分支、表达式或调用");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "Escu:de ESCR1_00");
        return OCHA_READY;
    }
};
} // namespace escude
