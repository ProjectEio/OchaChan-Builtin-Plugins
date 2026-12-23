#pragma once
#include "runtime/reader.hpp"
#include <charconv>

namespace qlie {
using namespace ocha::playback;
inline string trim(string_view s) {
    size_t i = s.find_first_not_of(" \r\t");
    return i == s.npos ? string{} : string(s.substr(i, s.find_last_not_of(" \r\t") - i + 1));
}
inline vector<string> fields(string_view s, char separator) {
    vector<string> parts;
    bool quoted = false;
    size_t start = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '"')
            quoted = !quoted;
        if (!quoted && i && s[i] == separator) {
            if (parts.size() >= 64)
                return {};
            parts.push_back(trim(s.substr(start, i - start)));
            start = separator == '\\' ? i : i + 1;
        }
    }
    if (quoted)
        return {};
    parts.push_back(trim(s.substr(start)));
    return parts;
}
struct Story : Resources {
    struct Op {
        vector<string> args;
        size_t skip = 0;
    };
    struct Script {
        map<string, size_t> labels;
        vector<Op> code;
    };
    map<string, Script> scripts;
    size_t bytes = 0;
    bool parse(const string &name) {
        auto file = read(name, 1u << 20);
        bytes += file.size();
        fingerprint =
            (fingerprint ^ ocha::runtime::fnv1a(file.data(), u32(file.size()))) * 16777619u;
        if (file.empty() || bytes > (12u << 20) || memchr(file.data(), 0, file.size()))
            return false;
        auto &unit = scripts[name];
        auto &code = unit.code;
        string_view raw((const char *)file.data(), file.size());
        auto source = raw.starts_with("\xef\xbb\xbf") ? string(raw.substr(3)) : utf8(raw);
        if (source.find("\xef\xbf\xbd") != string::npos)
            return false;
        string_view lines(source);
        vector<size_t> blocks;
        bool paragraph = false;
        while (!lines.empty()) {
            auto n = lines.find('\n');
            auto line = trim(lines.substr(0, n));
            lines.remove_prefix(n == lines.npos ? lines.size() : n + 1);
            if (line.size() > 8192 || code.size() > 50000)
                return false;
            if (line.empty()) {
                if (paragraph)
                    code.push_back({{"page"}});
                paragraph = false;
                continue;
            }
            if (line.starts_with("//"))
                continue;
            if (line.starts_with("@@@"))
                return false;
            if (line.starts_with("@@")) {
                if (!unit.labels.emplace(lower(line), code.size()).second)
                    return false;
                continue;
            }
            if (line[0] != '\\' && line[0] != '^') {
                code.push_back({{"line", line}});
                paragraph = true;
                continue;
            }
            vector<string> commands;
            if (line[0] == '\\')
                commands = fields(line, '\\');
            else if (auto j = line.find("^selectlabel,");
                     line.starts_with("^select,") && j != string::npos)
                commands = {line.substr(0, j), line.substr(j)};
            else
                commands = {line};
            if (commands.empty())
                return false;
            for (auto &command : commands) {
                auto a = fields(command, ',');
                if (a.empty())
                    return false;
                auto cmd = a[0] = lower(a[0]);
                auto count = a.size();
                if (cmd == "\\if" && count == 2)
                    blocks.push_back(code.size());
                else if (cmd == "\\else" && count == 1) {
                    if (blocks.empty() || code[blocks.back()].args[0] != "\\if")
                        return false;
                    code[blocks.back()].skip = code.size() + 1;
                    blocks.back() = code.size();
                } else if (cmd == "\\end" && count == 1) {
                    if (blocks.empty())
                        return false;
                    code[blocks.back()].skip = code.size() + 1;
                    blocks.pop_back();
                } else if (!(((cmd == "\\jmp" || cmd == "\\go" || cmd == "\\sub") && count == 3) ||
                             ((cmd == "\\r" || cmd == "\\ret") && count == 1) ||
                             ((cmd == "\\scp" || cmd == "\\cal" || cmd == "\\del") && count == 2) ||
                             ((cmd == "\\var" || cmd == "\\gvar" || cmd == "\\svar") &&
                              count >= 3) ||
                             ((cmd == "^select" || cmd == "^selectlabel") && count >= 2 &&
                              count <= 17)))
                    return false;
                code.push_back({std::move(a)});
            }
        }
        if (paragraph)
            code.push_back({{"page"}});
        return !code.empty() && blocks.empty();
    }
};
struct Machine {
    static constexpr int width = 1280, height = 720;
    Scene scene;
    Bookmark mark;
    vector<Choice> choices;
    string text;
    bool ended = false;
    const Story *arc = nullptr;
    struct Position {
        string script;
        size_t pc = 0;
    };
    Position at;
    vector<Position> stack;
    map<string, string> vars;
    string scope;
    int selected = -1;
    unsigned work = 0;
    string value(const string &s) const {
        if (s.size() >= 2 && s.front() == '"' && s.back() == '"')
            return s.substr(1, s.size() - 2);
        auto key = lower(s);
        if (key == "selffilename")
            return at.script;
        auto it = vars.find(key);
        return it == vars.end() ? s : it->second;
    }
    bool condition(const string &s, bool &test) {
        for (string op : {"==", "!=", ">=", "<=", ">", "<"}) {
            auto p = s.find(op);
            if (p == string::npos)
                continue;
            auto left = value(trim(s.substr(0, p))), right = value(trim(s.substr(p + op.size())));
            if (op == "==" || op == "!=")
                test = (left == right) == (op == "==");
            else {
                auto number = [](const string &s, int &out) {
                    auto [end, err] = from_chars(s.data(), s.data() + s.size(), out);
                    return err == errc() && end == s.data() + s.size();
                };
                int x, y;
                if (!number(left, x) || !number(right, y))
                    return false;
                test = op == ">" ? x > y : op == "<" ? x < y : op == ">=" ? x >= y : x <= y;
            }
            return true;
        }
        return false;
    }
    bool step(int answer = -1) {
        if (ended || mark.page >= 50000)
            return false;
        if (!choices.empty()) {
            if (answer < 0 || size_t(answer) >= choices.size() || mark.count >= mark.answers.size())
                return false;
            mark.answers[mark.count++] = u8(answer);
            selected = answer;
            vars["resultbtnint[0]"] = to_string(answer);
            choices.clear();
        } else if (answer != -1)
            return false;
        text.clear();
        while (++work <= 100000 && vars.size() <= 512 && stack.size() <= 64 &&
               text.size() < 32768) {
            auto &code = arc->scripts.at(at.script).code;
            if (at.pc == code.size()) {
                if (stack.empty())
                    return false;
                at = stack.back();
                stack.pop_back();
                continue;
            }
            auto &op = code[at.pc++];
            auto &a = op.args;
            auto &cmd = a[0];
            if (cmd == "line") {
                if (!text.empty())
                    text += '\n';
                text += a[1];
            } else if (cmd == "page") {
                if (!text.empty()) {
                    ++mark.page;
                    return true;
                }
            } else if (cmd == "\\var" || cmd == "\\svar" || cmd == "\\gvar") {
                for (size_t i = 2; i < a.size(); ++i)
                    vars.try_emplace(lower(a[i]), a[1] == "str" ? "" : "0");
            } else if (cmd == "\\cal") {
                auto p = a[1].find('=');
                if (!p || p == string::npos)
                    return false;
                vars[lower(trim(a[1].substr(0, p)))] = value(trim(a[1].substr(p + 1)));
            } else if (cmd == "\\del")
                vars.erase(lower(a[1]));
            else if (cmd == "\\if") {
                bool result;
                if (!condition(a[1], result))
                    return false;
                if (!result)
                    at.pc = op.skip;
            } else if (cmd == "\\else")
                at.pc = op.skip;
            else if (cmd == "\\end")
                continue;
            else if (cmd == "\\sub" || cmd == "\\jmp" || cmd == "\\go") {
                auto label = lower(value(a[1])), file = resourceName(value(a[2]));
                if (file.empty() || file == "self")
                    file = at.script;
                else if (file.find('/') == string::npos)
                    file = at.script.substr(0, at.script.rfind('/') + 1) + file;
                auto target = arc->scripts.find(file);
                if (target == arc->scripts.end() || !target->second.labels.count(label))
                    return false;
                if (cmd == "\\sub")
                    stack.push_back(at);
                at = {file, target->second.labels.at(label)};
            } else if (cmd == "\\ret") {
                if (stack.empty())
                    return false;
                at = stack.back();
                stack.pop_back();
            } else if (cmd == "\\scp")
                scope = lower(value(a[1]));
            else if (cmd == "\\r") {
                if (scope != "sys")
                    return false;
                ended = true;
                return false;
            } else if (cmd == "^select") {
                for (size_t i = 1; i < a.size(); ++i) {
                    if (a[i].empty())
                        return false;
                    choices.push_back({a[i], int(i - 1)});
                }
                ++mark.page;
                return true;
            } else if (cmd == "^selectlabel") {
                if (selected < 0 || size_t(selected + 1) >= a.size())
                    return false;
                auto name = value(a[selected + 1]);
                vars["avg_selectcurlabel"] = name;
                vars["#flag:" + name] = "1";
            } else
                return false;
        }
        return false;
    }
    bool restore(const Story &files, const string &entry, const Bookmark &saved) {
        if (!saved.page || saved.count > saved.answers.size() || saved.page > 50000 ||
            !files.scripts.count(entry))
            return false;
        arc = &files;
        at = {entry, 0};
        while (mark.page < saved.page) {
            int pick = -1;
            if (!choices.empty()) {
                if (mark.count == saved.count)
                    return false;
                pick = saved.answers[mark.count];
            }
            if (!step(pick))
                return false;
        }
        return mark.count == saved.count;
    }
    bool validate(unsigned &budget) {
        while (!ended && budget) {
            if (choices.empty()) {
                unsigned before = work;
                auto ok = step();
                if (work - before > budget)
                    return false;
                budget -= work - before;
                if (!ok)
                    return ended;
            } else {
                if (mark.count >= 32)
                    return false;
                for (size_t i = 0; i < choices.size(); ++i) {
                    Machine other = *this;
                    if (!other.step(int(i)) && !other.ended)
                        return false;
                    if (other.work - work > budget)
                        return false;
                    budget -= other.work - work;
                    if (!other.validate(budget))
                        return false;
                }
                return true;
            }
        }
        return ended;
    }
};
struct Runtime : Reader<Machine, Story> {
    Runtime() : Reader("qlie") {}
    int onParse(ocha_session env) {
        stop();
        string file = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(file.c_str()) || !lower(file).ends_with(".s"))
            return ocha_index_only(env, "FilePack 暂不能启动，需要独立的 QLIE 场景");
        path = ocha_data_dir(env);
        auto base = file.substr(0, file.rfind('/') + 1);
        entry = resourceName(file.substr(base.size()));
        auto list = ocha_list_files(env, ".s");
        char name[1025];
        map<string, Entry> scripts;
        while (ocha_next_path(&list, name, sizeof(name)) > 0) {
            if (!ocha_valid_path(name) || !string_view(name).starts_with(base))
                continue;
            string key = resourceName(name + base.size());
            auto full = path + "/" + name;
            auto n = fileSize(full);
            if (n > 1u << 20 || scripts.size() > 1024 ||
                !scripts.emplace(key, Entry{full, 0, u32(n)}).second)
                return ocha_index_only(env, "场景过大或重名");
        }
        for (auto &[key, data] : scripts) {
            arc.files[key] = data;
            if (!arc.parse(key))
                return ocha_index_only(env, ("QLIE 场景不完整或存在未支持的命令 " + key).c_str());
        }
        Machine check;
        unsigned limit = 500000;
        if (!check.restore(arc, entry, Bookmark{1}) || !check.validate(limit))
            return ocha_index_only(env, "QLIE 未到达输入、跳转错误或路线没有结束");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "QLIE AVG");
        return OCHA_READY;
    }
};
} // namespace qlie
