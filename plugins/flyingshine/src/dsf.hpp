#pragma once
#include "runtime/scene_state.hpp"
#include <charconv>

namespace flyingshine {
using namespace ocha::playback;

enum class Op {
    Page,
    Line,
    Choice,
    Assign,
    Add,
    Subtract,
    Jump,
    Conditional,
    File,
    Call,
    Return,
    Window,
    Close,
    Graphic,
    Position,
    Visible,
    Audio,
    Stop
};
struct Instruction {
    Op op;
    string name;
    vector<string> options;
    int a = 0, b = 0, c = 0;
    size_t target = 0;
    explicit Instruction(Op type) : op(type) {}
};

// DSF has line-oriented commands. Only TP/TL commits the accumulated lines.
// A CSQ consumes its own following lines, never the following opcode.
struct Program : Resources {
    vector<Instruction> code;
    map<string, int> variables;
    vector<string> scripts;
    map<string, size_t> offsets;
    size_t inputSize = 0;
    static bool identifier(string_view v) {
        return !v.empty() && v.size() <= 100 && all_of(v.begin(), v.end(), [](unsigned char ch) {
            return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                   (ch >= '0' && ch <= '9') || ch == '_';
        });
    }
    static bool number(string_view s, int &out) {
        auto end = s.data() + s.size();
        auto r = from_chars(s.data(), end, out);
        return r.ec == errc{} && r.ptr == end;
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
    bool lines(const string &name, vector<string> &out) {
        auto bytes = read(name, 4u << 20);
        if (bytes.empty() || (inputSize += bytes.size()) > (24u << 20))
            return false;
        string_view body(reinterpret_cast<const char *>(bytes.data()), bytes.size());
        if (body.starts_with("\xef\xbb\xbf"))
            return false;
        for (auto c : name)
            fingerprint = (fingerprint ^ u8(c)) * 16777619u;
        fingerprint = (fingerprint ^ 0xffu) * 16777619u;
        for (u8 c : bytes)
            fingerprint = (fingerprint ^ c) * 16777619u;
        while (!body.empty()) {
            size_t pos = body.find('\n');
            auto raw = body.substr(0, pos);
            body.remove_prefix(pos == string_view::npos ? body.size() : pos + 1);
            if (raw.ends_with('\r'))
                raw.remove_suffix(1);
            raw = trim(raw);
            if (raw.empty() || raw.starts_with("//"))
                continue;
            if (raw.size() > 4096 || out.size() >= 131072 ||
                any_of(raw.begin(), raw.end(),
                       [](unsigned char ch) { return (ch < 32 && ch != 9) || ch == 127; }))
                return false;
            auto value = utf8(raw);
            if (value.find("\xef\xbf\xbd") != string::npos || value.find('\0') != string::npos)
                return false;
            out.push_back(std::move(value));
        }
        return true;
    }
    bool definitions() {
        for (auto name : {"global.def", "system.def", "player.def"}) {
            if (!find(name))
                continue;
            vector<string> rows;
            if (!lines(name, rows))
                return false;
            for (auto &row : rows) {
                auto fields = words(row);
                int value;
                if (fields.size() != 3 || fields[0] != "NUM" || !fields[1].starts_with('$') ||
                    !identifier(string_view(fields[1]).substr(1)) || !number(fields[2], value))
                    return false;
                // Some DEF files repeat an identical NUM declaration.
                auto [it, inserted] = variables.emplace(lower(fields[1]), value);
                if ((!inserted && it->second != value) || variables.size() > 4096)
                    return false;
            }
        }
        variables.try_emplace("$b", 0);
        return true;
    }
    bool linkFile(const string &stem) {
        if (!identifier(stem))
            return false;
        string key = lower(stem) + ".dsf";
        if (offsets.contains(key))
            return true;
        if (scripts.size() >= 2048)
            return false;
        scripts.push_back(key);
        offsets.emplace(key, SIZE_MAX);
        return true;
    }
    bool resource(string &name, bool audio) const {
        name = lower(name);
        auto dot = name.find('.');
        string base = name.substr(0, dot);
        if (!identifier(base))
            return false;
        string resolved;
        auto match = [&](const char *suffix) {
            auto key = base + suffix;
            if (!find(key))
                return true;
            if (!resolved.empty())
                return false;
            resolved = key;
            return true;
        };
        if (audio) {
            if (!match(".wav") || !match(".ogg"))
                return false;
        } else {
            if (!match(".bmp") || !match(".png") || !match(".jpg") || !match(".jpeg"))
                return false;
        }
        if (resolved.empty() || (dot != string::npos && resolved != name))
            return false;
        name = audio ? base : resolved;
        return true;
    }
    static bool possibleText(const string &row, const string &first) {
        // An unrecognised command must not be folded into the next message.
        if (row.starts_with("//") ||
            string_view("#@*:$;\\[]%>").find(row.front()) != string_view::npos)
            return false;
        return first.size() == 1 || !all_of(first.begin(), first.end(), [](unsigned char ch) {
                   return (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_';
               });
    }
    bool compile(const string &name) {
        offsets.at(name) = code.size();
        vector<string> rows;
        if (!lines(name, rows))
            return false;
        map<string, size_t> labels;
        vector<pair<size_t, string>> jumps;
        string pending;
        for (size_t i = 0; i < rows.size(); ++i) {
            if (code.size() >= 262144)
                return false;
            const auto &line = rows[i];
            auto w = words(line);
            auto &cmd = w.front();
            const size_t n = w.size();
            auto arg = [&](size_t j, int &v, int lo, int hi) {
                return j < n && number(w[j], v) && v >= lo && v <= hi;
            };
            if (cmd == "TP" || cmd == "TL") {
                if (n != 1 || pending.find_first_not_of(" \t\n") == string::npos)
                    return false;
                code.emplace_back(cmd == "TP" ? Op::Page : Op::Line).name = std::move(pending);
                pending.clear();
                continue;
            }
            if (cmd == ">" && n == 1) {
                if (pending.size() >= 4096)
                    return false;
                pending += '\n';
                continue;
            }
            if (cmd.starts_with(':')) {
                string key = lower(cmd.substr(1));
                if (!pending.empty() || n != 1 || !identifier(key) ||
                    !labels.emplace(key, code.size()).second)
                    return false;
                continue;
            }
            Instruction ins(Op::Page);
            if (cmd == "CSQ") {
                if (n < 4 || n > 10 || w[1] != "0" || !pending.empty() ||
                    rows.size() - i - 1 < n - 2)
                    return false;
                ins.op = Op::Choice;
                for (size_t j = 2; j < n; ++j) {
                    string_view option = rows[++i];
                    // The original marks choices with a full-width space and a middle dot.
                    // Translated scripts use a dash with optional padding instead.
                    if (option.starts_with("　・"))
                        option.remove_prefix(string_view("　・").size());
                    else if (option.starts_with('-'))
                        option.remove_prefix(1);
                    else
                        return false;
                    option = trim(option);
                    if (w[j] != "1" || option.empty() || option.size() > 512)
                        return false;
                    ins.options.emplace_back(option);
                }
            } else if (cmd == "CALL" || cmd == "JF") {
                if (n != 2 || !linkFile(w[1]))
                    return false;
                ins.op = cmd == "CALL" ? Op::Call : Op::File;
                ins.name = lower(w[1]) + ".dsf";
            } else if (cmd == "RET") {
                if (n != 1)
                    return false;
                ins.op = Op::Return;
            } else if (cmd == "JMP" || cmd == "IF") {
                ins.op = cmd == "JMP" ? Op::Jump : Op::Conditional;
                if (cmd == "IF") {
                    static const vector<string> ops = {"==", "!=", ">", "<", ">=", "<="};
                    if (n != 6 || w[4] != "JMP" || !variables.contains(lower(w[1])) ||
                        !number(w[3], ins.a))
                        return false;
                    auto cmp = std::find(ops.begin(), ops.end(), w[2]);
                    if (cmp == ops.end())
                        return false;
                    ins.b = int(cmp - ops.begin());
                    ins.name = lower(w[1]);
                } else if (n != 2)
                    return false;
                jumps.emplace_back(code.size(), lower(w.back()));
            } else if (cmd[0] == '$') {
                if (n != 3 || !variables.contains(lower(cmd)) || !number(w[2], ins.a))
                    return false;
                if (w[1] == "=")
                    ins.op = Op::Assign;
                else if (w[1] == "+")
                    ins.op = Op::Add;
                else if (w[1] == "-")
                    ins.op = Op::Subtract;
                else
                    return false;
                ins.name = lower(cmd);
            } else if (cmd == "WOPEN") {
                if (n != 7 || w[1] != "0" || w[2] != "NOVEL" || w[3] != "0" || w[4] != "0" ||
                    w[5] != "640" || w[6] != "480")
                    return false;
                ins.op = Op::Window;
            } else if (cmd == "WCLOSE") {
                if (n != 2 || w[1] != "0")
                    return false;
                ins.op = Op::Close;
            } else if (cmd == "GL" || cmd == "GP" || cmd == "GS") {
                if (!arg(1, ins.a, 0, 31))
                    return false;
                if (cmd == "GL") {
                    ins.op = Op::Graphic;
                    if (n != 3 || !resource(w[2], false))
                        return false;
                    ins.name = w[2];
                } else if (cmd == "GP") {
                    ins.op = Op::Position;
                    if (n != 4 || !arg(2, ins.b, -8192, 8192) || !arg(3, ins.c, -8192, 8192))
                        return false;
                } else {
                    ins.op = Op::Visible;
                    if (n != 3 || !arg(2, ins.b, 0, 1))
                        return false;
                }
            } else if (cmd == "WVP") {
                ins.op = Op::Audio;
                if (!arg(1, ins.a, 0, 1))
                    return false;
                if (ins.a == 0 ? n != 3
                               : n != 6 || !arg(3, ins.b, 0, 1) || w[4] != "0" || w[5] != "0")
                    return false;
                if (!resource(w[2], true))
                    return false;
                ins.name = w[2];
            } else if (cmd == "WVS") {
                ins.op = Op::Stop;
                if (n != 3 || !arg(1, ins.a, 0, 1) || w[2] != "1")
                    return false;
            } else {
                if (!possibleText(line, cmd) || pending.size() + line.size() + 1 > 4096)
                    return false;
                if (!pending.empty() && pending.back() != '\n')
                    pending += '\n';
                pending += line;
                continue;
            }
            if (!pending.empty())
                return false;
            code.push_back(std::move(ins));
        }
        if (!pending.empty() || code.size() == offsets.at(name) ||
            (code.back().op != Op::Return && code.back().op != Op::Jump &&
             code.back().op != Op::File))
            return false;
        for (auto &[i, key] : jumps) {
            auto dest = labels.find(key);
            if (dest == labels.end() || dest->second == code.size())
                return false;
            code[i].target = dest->second;
        }
        return true;
    }
    bool parse() {
        if (!definitions() || !linkFile("start"))
            return false;
        for (size_t i = 0; i < scripts.size(); ++i) {
            // Discovering the next CALL can grow scripts.
            const string name = scripts[i];
            if (!compile(name))
                return false;
        }
        return resolve();
    }
    bool resolve() {
        bool complete = true;
        for (auto &ins : code) {
            if (ins.op != Op::Call && ins.op != Op::File)
                continue;
            ins.target = offsets.at(ins.name);
            if (ins.target >= code.size())
                complete = false;
        }
        return complete;
    }
};
} // namespace flyingshine
