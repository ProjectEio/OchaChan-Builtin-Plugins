#pragma once
#include "runtime/reader.hpp"
#include <charconv>

namespace siglus {
using namespace ocha::playback;

inline string_view strip(string_view s) {
    auto i = s.find_first_not_of(" \r\t");
    return i == s.npos ? string_view{} : s.substr(i, s.find_last_not_of(" \r\t") - i + 1);
}
struct Tokens {
    string_view rest;
    bool take(string_view token) {
        rest = strip(rest);
        if (!rest.starts_with(token))
            return false;
        rest.remove_prefix(token.size());
        return true;
    }
    bool integer(int &v) {
        rest = strip(rest);
        if (rest.empty())
            return false;
        auto [pos, err] = from_chars(rest.data(), rest.data() + rest.size(), v);
        if (err != errc())
            return false;
        rest.remove_prefix(size_t(pos - rest.data()));
        return true;
    }
    bool slot(int &v) {
        return take("a") && take("[") && integer(v) && v >= 0 && v < 2048 && take("]");
    }
    bool quoted(string &s) {
        if (!take("\""))
            return false;
        auto n = rest.find('"');
        if (n == rest.npos || !n || n > 512)
            return false;
        s = string(rest.substr(0, n));
        rest.remove_prefix(n + 1);
        return true;
    }
    bool done() const { return strip(rest).empty(); }
};
struct Instruction {
    enum Op { Say, Select, Jump, Assign, Add, End } op;
    string value;
    vector<Choice> options;
    int slot = 0, number = 0, condition = -1, match = 0;
    explicit Instruction(Op op) : op(op) {}
};
struct Project : Resources {
    map<string, vector<Instruction>> scenes;
    string error;
    size_t bytes = 0, lines = 0;
    // A scene is an SS compilation unit. Compile every referenced unit before
    // exposing any menu. An unknown command must never become dialogue.
    bool compile(const string &name, unsigned depth = 0) {
        if (scenes.count(name))
            return true;
        if (depth > 64 || scenes.size() > 1024 || !ocha_valid_path(name.c_str()))
            return false;
        auto data = read(name, 2u << 20);
        bytes += data.size();
        if (data.empty() || bytes > 16u << 20 || memchr(data.data(), 0, data.size())) {
            error = "缺少或无法读取 SS 场景 " + name;
            return false;
        }
        fingerprint =
            (fingerprint ^ ocha::runtime::fnv1a(data.data(), u32(data.size()))) * 16777619u;
        string_view script((const char *)data.data(), data.size());
        if (script.starts_with("\xef\xbb\xbf"))
            script.remove_prefix(3);
        auto &code = scenes[name];
        bool header = false;
        int selector = -1, lineNo = 0;
        set<int> cases;
        while (!script.empty()) {
            if (++lines > 100000)
                return false;
            ++lineNo;
            auto n = script.find('\n');
            auto line = strip(script.substr(0, n));
            script.remove_prefix(n == script.npos ? script.size() : n + 1);
            if (line.empty() || line.starts_with("//"))
                continue;
            error = name + " 第 " + to_string(lineNo) + " 行未支持或语法错误";
            if (!header) {
                if (line != "#z00")
                    return false;
                header = true;
                continue;
            }
            Tokens t{line};
            if (selector == -1 && t.take("switch")) {
                if (!t.take("(") || !t.slot(selector) || !t.take(")") || !t.take("{") || !t.done())
                    return false;
                cases.clear();
                continue;
            }
            Instruction inst(Instruction::End);
            if (selector >= 0) {
                if (line == "}") {
                    if (cases.empty())
                        return false;
                    selector = -1;
                    continue;
                }
                if (!t.take("case") || !t.take("(") || !t.integer(inst.match) || !t.take(")") ||
                    !cases.insert(inst.match).second)
                    return false;
                inst.condition = selector;
            }
            if (t.take("jump")) {
                if (!t.take("(") || !t.quoted(inst.value) || !t.take(")") || !t.done())
                    return false;
                inst.op = Instruction::Jump;
                inst.value = resourceName(inst.value + ".ss");
                if (!ocha_valid_path(inst.value.c_str()))
                    return false;
            } else if (t.take("owari")) {
                if (!t.done())
                    return false;
            } else if (selector >= 0)
                return false;
            else if (t.slot(inst.slot)) {
                if (t.take("+="))
                    inst.op = Instruction::Add;
                else if (t.take("="))
                    inst.op = Instruction::Assign;
                else
                    return false;
                if (inst.op == Instruction::Assign && t.take("sel")) {
                    inst.op = Instruction::Select;
                    if (!t.take("("))
                        return false;
                    do {
                        string label;
                        if (!t.quoted(label) || inst.options.size() >= 16)
                            return false;
                        inst.options.push_back({label, int(inst.options.size())});
                    } while (t.take(","));
                    if (!t.take(")"))
                        return false;
                } else if (!t.integer(inst.number))
                    return false;
                if (!t.done())
                    return false;
            } else if (line.ends_with("r") && line.size() > 1 && line.size() < 8192 &&
                       (u8(line.front()) >= 128 || line.front() == '"')) {
                inst.op = Instruction::Say;
                line.remove_suffix(1);
                if (line.starts_with('"')) {
                    if (line.size() < 3 || !line.ends_with('"'))
                        return false;
                    line = line.substr(1, line.size() - 2);
                }
                inst.value = string(line);
            } else
                return false;
            code.push_back(std::move(inst));
        }
        if (!header || selector != -1 || code.empty())
            return false;
        for (auto &op : code)
            if (op.op == Instruction::Jump && !compile(op.value, depth + 1))
                return false;
        return true;
    }
};
struct Machine {
    static constexpr int width = 1280, height = 720;
    const Project *project = nullptr;
    const vector<Instruction> *code = nullptr;
    Scene scene;
    Bookmark mark;
    string text;
    vector<Choice> choices;
    bool ended = false;
    map<int, int> vars;
    size_t pc = 0, work = 0;
    int destination = 0;
    bool step(int answer = -1) {
        if (ended || mark.page >= 50000)
            return false;
        if (!choices.empty()) {
            if (answer < 0 || size_t(answer) >= choices.size() || mark.count == mark.answers.size())
                return false;
            mark.answers[mark.count++] = u8(answer);
            vars[destination] = choices[answer].result;
            choices.clear();
        } else if (answer != -1)
            return false;
        text.clear();
        while (pc < code->size()) {
            if (++work > 200000)
                return false;
            auto &op = (*code)[pc++];
            if (op.condition >= 0 && vars[op.condition] != op.match)
                continue;
            switch (op.op) {
            case Instruction::Say:
                text = op.value;
                ++mark.page;
                return true;
            case Instruction::Select:
                choices = op.options;
                destination = op.slot;
                ++mark.page;
                return true;
            case Instruction::Jump:
                code = &project->scenes.at(op.value);
                pc = 0;
                break;
            case Instruction::Assign:
                vars[op.slot] = op.number;
                break;
            case Instruction::Add:
                vars[op.slot] = int32_t(u32(vars[op.slot]) + u32(op.number));
                break;
            case Instruction::End:
                ended = true;
                return false;
            }
        }
        ended = true;
        return false;
    }
    bool restore(const Project &arc, const string &entry, const Bookmark &saved) {
        if (!saved.page || saved.page > 50000 || saved.count > saved.answers.size() ||
            !arc.scenes.count(entry))
            return false;
        project = &arc;
        code = &arc.scenes.at(entry);
        while (mark.page < saved.page) {
            int answer = -1;
            if (!choices.empty()) {
                if (mark.count == saved.count)
                    return false;
                answer = saved.answers[mark.count];
            }
            if (!step(answer))
                return false;
        }
        return mark.count == saved.count;
    }
    bool check(unsigned &limit, size_t &instructions) {
        while (!ended) {
            if (!limit)
                return false;
            --limit;
            if (choices.empty()) {
                auto before = work;
                bool ok = step();
                if (work - before > instructions)
                    return false;
                instructions -= work - before;
                if (!ok)
                    return ended;
            } else {
                if (mark.count >= 48)
                    return false;
                for (size_t i = 0; i < choices.size(); ++i) {
                    Machine branch = *this;
                    if (!branch.step(int(i)) && !branch.ended)
                        return false;
                    if (branch.work - work > instructions)
                        return false;
                    instructions -= branch.work - work;
                    if (!branch.check(limit, instructions))
                        return false;
                }
                return true;
            }
        }
        return true;
    }
};
struct Runtime : Reader<Machine, Project> {
    Runtime() : Reader("siglus") {}
    int onParse(ocha_session env) {
        stop();
        string menu = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(menu.c_str()) || !lower(menu).ends_with(".ss"))
            return ocha_index_only(env, "Scene.pck 暂不支持，当前仅执行独立 SS 工程");
        auto root = menu.substr(0, menu.rfind('/') + 1);
        path = ocha_data_dir(env);
        auto list = ocha_list_files(env, ".ss");
        char item[1025];
        while (ocha_next_path(&list, item, sizeof(item)) > 0) {
            if (!ocha_valid_path(item) || !string_view(item).starts_with(root))
                continue;
            auto key = resourceName(item + root.size());
            auto full = path + "/" + item;
            auto n = fileSize(full);
            if (n && n <= 2u << 20 && !arc.files.emplace(key, Entry{full, 0, u32(n)}).second)
                return ocha_index_only(env, "SS 文件名重复");
        }
        entry = resourceName(menu.substr(root.size()));
        if (!arc.compile(entry))
            return ocha_index_only(env, arc.error.empty() ? "SS 工程超限" : arc.error.c_str());
        Machine check;
        unsigned count = 50000;
        size_t instructions = 1000000;
        if (!check.restore(arc, entry, Bookmark{1}) || !check.check(count, instructions))
            return ocha_index_only(env, "SS 未到达交互或分支执行超限");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "Siglus SS");
        return OCHA_READY;
    }
};
} // namespace siglus
