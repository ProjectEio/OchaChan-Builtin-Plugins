#pragma once
#include "runtime/reader.hpp"
#include "archive.hpp"
#include <charconv>
namespace emon {
using namespace ocha::playback;
// The Emon command grammar and page/call semantics are described by
// 1wc10086/KizunaEngine, enginego/brand/emon/{script,vm}. #Jump to a file
// pushes a frame. #End pops just that frame; #ScriptEnd stops the VM.
inline string trim(string_view s) {
    auto p = s.find_first_not_of(" \r\t");
    if (p == string_view::npos)
        return {};
    return string(s.substr(p, s.find_last_not_of(" \r\t") - p + 1));
}
inline bool identifier(const string &s) {
    return !s.empty() && s.size() <= 128 && none_of(s.begin(), s.end(), [](u8 c) {
        return c < 128 && !(c >= 'A' && c <= 'Z') && !(c >= 'a' && c <= 'z') &&
               !(c >= '0' && c <= '9') && c != '_';
    });
}
inline bool integer(const string &s, int &v) {
    auto last = s.data() + s.size();
    auto result = from_chars(s.data(), last, v);
    return result.ec == errc() && result.ptr == last;
}
inline bool validText(string_view s) {
    for (size_t p = 0; p < s.size();) {
        unsigned b = u8(s[p++]);
        if (b < 128)
            continue;
        if (b < 0xc2 || b > 0xf4)
            return false;
        unsigned n = b < 224 ? 1 : b < 240 ? 2 : 3;
        unsigned cp = b & (0x7f >> (n + 1));
        if (p + n > s.size())
            return false;
        for (unsigned j = 0; j < n; j++) {
            unsigned next = u8(s[p++]);
            if ((next & 192) != 128)
                return false;
            cp = cp * 64 + (next & 63);
        }
        if ((n == 2 && cp < 2048) || (n == 3 && cp < 65536) || cp > 0x10ffff ||
            (cp >= 0xd800 && cp <= 0xdfff))
            return false;
    }
    return true;
}
struct Statement {
    string tag;
    vector<string> args;
    string var, cmp;
    int value = 0, x = 0, y = 0;
    u32 target = 0;
    bool call = false;
    bool expression(string s, bool assign) {
        auto at = s.find_first_of("=!<>+-");
        if (at == string::npos)
            return false;
        var = lower(trim(string_view(s).substr(0, at)));
        cmp = s.substr(at, 1 + (at + 1 < s.size() && s[at + 1] == '='));
        if (!identifier(var) || !integer(trim(string_view(s).substr(at + cmp.size())), value))
            return false;
        return assign ? (cmp == "=" || cmp == "+=" || cmp == "-=")
                      : (cmp == "==" || cmp == "!=" || cmp == ">" || cmp == "<" || cmp == ">=" ||
                         cmp == "<=");
    }
    bool matches(int v) const {
        if (cmp == "==")
            return v == value;
        if (cmp == "!=")
            return v != value;
        if (cmp == ">")
            return v > value;
        if (cmp == "<")
            return v < value;
        if (cmp == ">=")
            return v >= value;
        return v <= value;
    }
};
struct Program : Resources {
    vector<Statement> code;
    unordered_map<string, u32> starts;
    set<string> checked;
    u64 cost = 0;
    bool asset(string &name, bool image) {
        name = resourceName(name);
        auto it = files.find(name);
        if (!ocha_valid_path(name.c_str()) || it == files.end() ||
            !name.ends_with(image ? ".bmp" : ".wav"))
            return false;
        bool first = checked.insert(name).second;
        if (!image)
            name.resize(name.size() - 4);
        if (!first)
            return true;
        cost += it->second.size;
        if (cost > 128u << 20)
            return false;
        if (image) {
            Image pic;
            return loadBitmap(it->second.read(), pic);
        }
        Vorbis v;
        Track t(v);
        return t.open(*this, name, false) && t.channels && t.wavSize % (2 * t.channels) == 0 &&
               t.refill();
    }
    bool check(Statement &row) {
        auto &cmd = row.tag;
        auto &a = row.args;
        if (cmd == "start" || cmd == "end" || cmd == "scriptend" || cmd == "page" || cmd == "hit" ||
            cmd == "return" || cmd == "clearmessage" || cmd == "null")
            return a.empty();
        if (cmd == "text")
            return a.size() == 1 && !a[0].empty();
        if (cmd == "string")
            return a.size() == 1 && identifier(a[0]);
        if (cmd == "number" || cmd == "setnumber")
            return a.size() == 1 && row.expression(a[0], true);
        if (cmd == "scenename")
            return a.size() == 1 && identifier(a[0]);
        if (cmd == "jump" || cmd == "ifjump") {
            if ((cmd == "jump" && a.size() != 1) ||
                (cmd == "ifjump" && (a.size() != 2 || !row.expression(a[1], false))))
                return false;
            a[0] = resourceName(a[0]);
            row.call = a[0].ends_with(".txt");
            return row.call ? ocha_valid_path(a[0].c_str()) && files.contains(a[0])
                            : identifier(a[0]);
        }
        if (cmd == "sound" || cmd == "music") {
            if (a.size() != 1)
                return false;
            if (cmd == "music" && (lower(a[0]) == "null" || a[0] == "0")) {
                a[0].clear();
                return true;
            }
            return asset(a[0], false);
        }
        if (cmd == "clearsprite") {
            if (a.empty() || a.size() > 2 || !(lower(a[0]) == "main" || a[0] == "メイン"))
                return false;
            return a.size() == 1 ||
                   (integer(a[1], row.value) && row.value >= 0 && row.value <= 0xffffff);
        }
        if (cmd == "setsprite" || cmd == "setsprpos") {
            bool create = cmd == "setsprite";
            if (create) {
                if ((a.size() != 6 && a.size() != 7) ||
                    (lower(a[1]) != "main" && a[1] != "メイン") || lower(a[2]) != "back" ||
                    (a.size() == 7 && lower(a[5]) != "dispon") || !asset(a.back(), true))
                    return false;
            } else if (a.size() != 3)
                return false;
            return identifier(a[0]) && lower(a[0]) != "main" && a[0] != "メイン" &&
                   integer(a[create ? 3 : 1], row.x) && integer(a[create ? 4 : 2], row.y) &&
                   row.x >= -8192 && row.x <= 8192 && row.y >= -8192 && row.y <= 8192;
        }
        return false;
    }
    bool line(string_view s) {
        bool inlineText = false;
        while (!s.empty()) {
            if (code.size() >= 50000)
                return false;
            auto &row = code.emplace_back();
            if (s.front() != '#') {
                auto part = s.substr(0, s.find('#'));
                row.tag = inlineText ? "append" : "text";
                row.args.emplace_back(part);
                inlineText = true;
                s.remove_prefix(part.size());
                continue;
            }
            s.remove_prefix(1);
            auto name = s.substr(
                0, s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"));
            if (name.empty())
                return false;
            row.tag = lower(string(name));
            s.remove_prefix(name.size());
            if (s.starts_with('(')) {
                s.remove_prefix(1);
                bool quoted = false, closed = false;
                size_t start = 0;
                for (size_t j = 0; j < s.size(); j++) {
                    if (s[j] == '"')
                        quoted = !quoted;
                    if (quoted)
                        continue;
                    if (s[j] == '(')
                        return false;
                    if (s[j] != ',' && s[j] != ')')
                        continue;
                    string arg = trim(s.substr(start, j - start));
                    if (arg.size() >= 2 && arg.front() == '"' && arg.back() == '"')
                        arg = arg.substr(1, arg.size() - 2);
                    if (arg.find('"') != string::npos || arg.find('#') != string::npos ||
                        row.args.size() >= 8)
                        return false;
                    if (!arg.empty() || j)
                        row.args.push_back(std::move(arg));
                    start = j + 1;
                    if (s[j] == ')') {
                        s.remove_prefix(start);
                        closed = true;
                        break;
                    }
                }
                if (!closed)
                    return false;
            }
            if (!check(row))
                return false;
            if (row.tag == "return" || row.tag == "string")
                inlineText = true;
        }
        return true;
    }
    bool parse(string key) {
        vector<string> queue{key};
        for (size_t i = 0; i < queue.size(); i++) {
            if (starts.contains(queue[i]))
                continue;
            if (starts.size() >= 64)
                return false;
            auto it = files.find(queue[i]);
            if (it == files.end() || it->second.size > (2u << 20))
                return false;
            auto b = it->second.read();
            cost += b.size();
            if (b.empty() || cost > 128u << 20)
                return false;
            fingerprint = (fingerprint * 16777619u) ^ ocha::runtime::fnv1a(b.data(), u32(b.size()));
            string_view raw(reinterpret_cast<const char *>(b.data()), b.size());
            if (raw.starts_with("\xef\xbb\xbf")) {
                raw.remove_prefix(3);
                if (!validText(raw))
                    return false;
            }
            string source = validText(raw) ? string(raw) : utf8(raw);
            if (source.find("\xef\xbf\xbd") != string::npos ||
                any_of(source.begin(), source.end(),
                       [](u8 c) { return c < 32 && c != '\t' && c != '\r' && c != '\n'; }))
                return false;
            const auto first = code.size();
            starts.emplace(queue[i], u32(first));
            for (size_t p = 0; p < source.size();) {
                auto e = source.find('\n', p);
                auto r = trim(string_view(source).substr(p, e - p));
                if (r.size() > 8192 || !line(r))
                    return false;
                if (e == string::npos)
                    break;
                p = e + 1;
            }
            if (first == code.size() || (!i && code[first].tag != "start") ||
                (code.back().tag != "end" && code.back().tag != "scriptend"))
                return false;
            map<string, u32> labels;
            for (size_t j = first; j < code.size(); ++j) {
                auto &r = code[j];
                if (r.tag == "scenename" && !labels.emplace(lower(r.args[0]), u32(j + 1)).second)
                    return false;
                if (r.tag == "start" && j != first)
                    return false;
            }
            for (size_t j = first; j < code.size(); ++j) {
                auto &r = code[j];
                if (r.tag != "jump" && r.tag != "ifjump")
                    continue;
                if (r.call)
                    queue.push_back(r.args[0]);
                else {
                    auto dest = labels.find(r.args[0]);
                    if (dest == labels.end())
                        return false;
                    r.target = dest->second;
                }
            }
        }
        for (auto &r : code)
            if (r.call)
                r.target = starts.at(r.args[0]);
        return true;
    }
};
struct Interpreter {
    static constexpr int width = 800, height = 600;
    Scene scene;
    string text;
    vector<Choice> choices;
    Bookmark mark;
    const Program *program = nullptr;
    vector<u32> frames;
    map<string, int> variables, sprites;
    u32 pc = 0, budget = 150000;
    bool clear = false, ended = false;
    bool step(int choice = -1) {
        if (choice != -1 || ended || !program)
            return false;
        if (clear)
            text.clear();
        clear = false;
        scene.effect.clear();
        while (pc < program->code.size() && budget) {
            --budget;
            auto &r = program->code[pc++];
            auto &op = r.tag;
            auto &a = r.args;
            if (op == "end" && !frames.empty()) {
                pc = frames.back();
                frames.pop_back();
                continue;
            }
            if (op == "scriptend" || op == "end") {
                ended = text.empty();
                return false;
            }
            if (op == "text" || op == "append") {
                if (op == "text" && !text.empty() && !text.ends_with('\n'))
                    text += '\n';
                text += a[0];
            } else if (op == "return")
                text += '\n';
            else if (op == "string") {
                auto v = variables.find(lower(a[0]));
                if (v == variables.end())
                    return false;
                text += to_string(v->second);
            } else if (op == "page" || op == "hit") {
                if (text.empty())
                    continue;
                clear = op == "page";
                ++mark.page;
                return true;
            } else if (op == "clearmessage")
                text.clear();
            else if (op == "number" || op == "setnumber") {
                auto &v = variables[r.var];
                v = r.cmp == "="
                        ? r.value
                        : int32_t(u32(v) + (r.cmp == "+=" ? u32(r.value) : 0u - u32(r.value)));
            } else if (op == "jump" || op == "ifjump") {
                if (op == "ifjump") {
                    auto v = variables.find(r.var);
                    if (v == variables.end())
                        return false;
                    if (!r.matches(v->second))
                        continue;
                }
                if (r.call) {
                    if (frames.size() >= 32)
                        return false;
                    frames.push_back(pc);
                }
                pc = r.target;
            } else if (op == "music")
                scene.music = a[0];
            else if (op == "sound")
                scene.effect = a[0];
            else if (op == "clearsprite")
                scene.clearColor = 0xff000000u | ((u32(r.value) & 255) << 16) |
                                   (u32(r.value) & 0xff00) | (u32(r.value) >> 16);
            else if (op == "setsprite" || op == "setsprpos") {
                auto name = lower(a[0]);
                if (op == "setsprpos" && !sprites.contains(name))
                    return false;
                auto index = sprites.try_emplace(name, int(sprites.size())).first->second;
                auto &sp = scene.sprites[index];
                sp.x = float(r.x);
                sp.y = float(r.y);
                if (op == "setsprite")
                    sp.file = a.back();
            }
            if (text.size() > 8192 || variables.size() > 4096 || sprites.size() > 64)
                return false;
        }
        return false;
    }
    bool restore(const Program &p, const string &, const Bookmark &save) {
        if (!save.page || save.page > 150000 || save.count)
            return false;
        program = &p;
        while (mark.page < save.page)
            if (!step())
                return false;
        return true;
    }
};

struct Runtime : Reader<Interpreter, Program> {
    Runtime() : Reader("emon") {}
    int onParse(ocha_session env) {
        stop();
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        path = ocha_data_dir(env);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        auto base = entry.substr(0, entry.rfind('/') + 1);
        string main;
        auto add = [&](string name, Entry item) {
            name = resourceName(name);
            if (arc.files.size() >= 10000 || !ocha_valid_path(name.c_str()))
                return false;
            return arc.files.emplace(name, item).second;
        };
        if (!lower(entry).ends_with(".txt")) {
            auto file = path + "/" + entry;
            if (!catalog(arc, file))
                return ocha_index_only(env, "Emon 需要有效的明文 RREDATA 目录与原始或 LZSS 剧本");
            main = "asmainscript.txt";
        } else
            main = resourceName(entry.substr(base.size()));
        for (auto ext : {".txt", ".wav", ".bmp"}) {
            char f[1025];
            auto list = ocha_list_files(env, ext);
            while (ocha_next_path(&list, f, sizeof(f)) > 0) {
                string file = f;
                if (!file.starts_with(base))
                    continue;
                if (!ocha_valid_path(f))
                    return OCHA_API_ERROR;
                auto name = path + "/" + file;
                auto n = fileSize(name);
                if (n > UINT32_MAX || !add(file.substr(base.size()), {name, 0, u32(n)}))
                    return ocha_index_only(env, "Emon 同名资源或文件过大");
            }
        }
        if (!arc.parse(main))
            return ocha_index_only(env, "Emon 缺少入口、场景或资源，或含有未支持的指令");
        Interpreter test;
        test.program = &arc;
        while (test.step()) {
        }
        if (!test.ended || !test.mark.page)
            return ocha_index_only(env, "Emon 剧本未形成完整分页流程，或有循环及变量错误");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "Emon Script");
        return OCHA_READY;
    }
};
} // namespace emon
