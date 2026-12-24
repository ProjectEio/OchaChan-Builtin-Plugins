#pragma once
#include "runtime/scene_state.hpp"
#include <charconv>
#include <set>

namespace flyingshine {
using namespace ocha::playback;

enum class Op {
    Text,
    Break,
    Page,
    Line,
    Choice,
    Assign,
    Add,
    Subtract,
    Jump,
    Conditional,
    Unless,
    File,
    Call,
    Return,
    Boundary,
    Window,
    Close,
    Graphic,
    Position,
    Visible,
    Show,
    Hide,
    Transition,
    Hold,
    Frame,
    Move,
    Run,
    Audio,
    Stop,
    Movie,
    EndMovie,
    TextMode,
    Box,
    Clear,
    Font
};
enum class Window { Closed, Novel, Scenario, Demo, Movie, Title, Replay };
struct Instruction {
    Op op;
    string name;
    vector<string> options;
    int a = 0, b = 0, c = 0, d = 0, e = 0;
    size_t target = SIZE_MAX;
    unsigned file = 0, line = 0;
    explicit Instruction(Op type) : op(type) {}
};

struct Source : Resources {
    vector<Instruction> code;
    map<string, int> variables;
    vector<string> globals;
    vector<string> scripts;
    map<string, size_t> offsets;
    size_t inputSize = 0;
    string error, current;
    unsigned row = 0;
    bool title = false;

    bool fail(string message) {
        if (error.empty()) {
            error = "DSF ";
            if (!current.empty()) {
                error += current;
                if (row)
                    error += " 第 " + to_string(row) + " 行";
                error += " ";
            }
            error += message;
        }
        return false;
    }
    void locate(const Instruction &cmd) {
        current = scripts.at(cmd.file);
        row = cmd.line;
    }
    static bool identifier(string_view v) {
        return !v.empty() && v.size() <= 100 && all_of(v.begin(), v.end(), [](unsigned char ch) {
            return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                   (ch >= '0' && ch <= '9') || ch == '_';
        });
    }
    static bool number(string_view s, int &out) {
        if (s.empty())
            return false;
        auto end = s.data() + s.size();
        auto r = from_chars(s.data(), end, out);
        return r.ec == errc{} && r.ptr == end;
    }
    static bool coordinate(string_view s, int &value) {
        // The GP operands can be written as a sum of signed offsets.
        int64_t result = 0;
        for (unsigned count = 0; !s.empty(); ++count) {
            if (count >= 8)
                return false;
            auto end = s.find_first_of("+-", 1);
            auto t = s.substr(0, end);
            if (t[0] == '+')
                t.remove_prefix(1);
            int part;
            if (!number(t, part))
                return false;
            result += part;
            s.remove_prefix(end == s.npos ? s.size() : end);
        }
        if (result < -8192 || result > 8192)
            return false;
        value = int(result);
        return true;
    }
    static string_view trim(string_view s) {
        auto start = s.find_first_not_of(" \t");
        if (start == string_view::npos)
            return {};
        return s.substr(start, s.find_last_not_of(" \t") - start + 1);
    }
    static vector<string> words(string_view s) {
        vector<string> parts;
        while (!s.empty() && parts.size() <= 20) {
            size_t pos = s.find_first_of(" \t");
            parts.emplace_back(s.substr(0, pos));
            if (pos == string_view::npos)
                break;
            s = trim(s.substr(pos));
        }
        return parts;
    }
    struct Row {
        unsigned number;
        string text;
    };
    bool lines(const string &name, vector<Row> &out) {
        current = name;
        row = 0;
        auto bytes = read(name, 4u << 20);
        if (bytes.empty())
            return fail("剧本不存在或无法读取");
        if ((inputSize += bytes.size()) > (32u << 20))
            return fail("剧本过大");
        string_view body(reinterpret_cast<const char *>(bytes.data()), bytes.size());
        if (body.starts_with("\xef\xbb\xbf"))
            return fail("需要 CP932 编码");
        for (auto c : name)
            fingerprint = (fingerprint ^ u8(c)) * 16777619u;
        fingerprint = (fingerprint ^ 0xffu) * 16777619u;
        for (u8 c : bytes)
            fingerprint = (fingerprint ^ c) * 16777619u;
        while (!body.empty()) {
            ++row;
            size_t pos = body.find('\n');
            auto raw = body.substr(0, pos);
            body.remove_prefix(pos == string_view::npos ? body.size() : pos + 1);
            if (raw.ends_with('\r'))
                raw.remove_suffix(1);
            raw = trim(raw);
            if (raw.empty() || raw.starts_with('/'))
                continue;
            if (raw.size() > 4096 || out.size() >= 131072 ||
                any_of(raw.begin(), raw.end(),
                       [](unsigned char ch) { return (ch < 32 && ch != 9) || ch == 127; }))
                return fail("行长度或字符无效");
            auto value = utf8(raw);
            if (value.find("\xef\xbf\xbd") != string::npos || value.find('\0') != string::npos ||
                value.empty())
                return fail("字符编码错误");
            out.push_back({row, std::move(value)});
        }
        return true;
    }
    bool definitions() {
        set<string> persistent;
        for (string name : {"global.def", "system.def", "player.def", "omake.def"}) {
            if (!find(name))
                continue;
            vector<Row> rows;
            if (!lines(name, rows))
                return false;
            for (auto &item : rows) {
                row = item.number;
                auto fields = words(item.text);
                int value;
                if (fields.size() != 3 || fields[0] != "NUM" || !fields[1].starts_with('$') ||
                    !identifier(string_view(fields[1]).substr(1)) || !number(fields[2], value))
                    return fail("NUM 声明无效");
                string key = lower(fields[1]);
                auto [it, inserted] = variables.emplace(key, value);
                if ((!inserted && it->second != value) || variables.size() > 4096)
                    return fail("变量声明冲突或过多");
                if (name == "global.def" || name == "omake.def")
                    persistent.insert(key);
            }
        }
        if (persistent.size() > 1024)
            return fail("全局变量过多");
        globals.assign(persistent.begin(), persistent.end());
        variables.try_emplace("$b", 0);
        return true;
    }
    bool linkFile(const string &stem) {
        if (!identifier(stem))
            return fail("文件名无效");
        string key = lower(stem) + ".dsf";
        if (offsets.contains(key))
            return true;
        if (scripts.size() >= 2048)
            return fail("脚本数量过多");
        scripts.push_back(key);
        offsets.emplace(key, SIZE_MAX);
        return true;
    }
};
} // namespace flyingshine
