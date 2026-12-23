#pragma once
#include "runtime/resources.hpp"
#include <charconv>
#include <cmath>

namespace nitroplus {
using namespace ocha::playback;
struct Command {
    string fn;
    vector<string> args;
    vector<vector<Command>> branches;
};
struct Program : Resources {
    map<string, vector<Command>> functions;
    set<string> included;
    string error;
    size_t total = 0, nodes = 0;
    bool chapter = false;
    struct Parser {
        Program &program;
        string_view input;
        unsigned depth;
        bool space() {
            for (;;) {
                auto i = input.find_first_not_of(" \t\r\n");
                input.remove_prefix(i == input.npos ? input.size() : i);
                if (!input.starts_with("//"))
                    return true;
                auto n = input.find('\n');
                input.remove_prefix(n == input.npos ? input.size() : n + 1);
            }
        }
        bool take(string_view token) {
            space();
            if (!input.starts_with(token))
                return false;
            input.remove_prefix(token.size());
            return true;
        }
        string word() {
            space();
            if (input.empty())
                return {};
            if (take("\"")) {
                auto end = input.find('"');
                if (end == input.npos || end > 256)
                    return {};
                string s(input.substr(0, end));
                input.remove_prefix(end + 1);
                return s;
            }
            auto end = input.find_first_of(" \t\r\n{}();,\"");
            if (end == input.npos || end > 256)
                return {};
            string s(input.substr(0, end));
            input.remove_prefix(end);
            return s;
        }
        bool block(vector<Command> &body, unsigned level) {
            if (level > 16 || !take("{"))
                return false;
            while (!take("}")) {
                if (++program.nodes > 20000)
                    return false;
                Command c;
                c.fn = word();
                if (c.fn.empty())
                    return false;
                if (c.fn == "select") {
                    if (!take("{"))
                        return false;
                    while (!take("}")) {
                        if (word() != "case" || c.args.size() >= 32)
                            return false;
                        c.args.push_back(word());
                        c.branches.emplace_back();
                        if (c.args.back().empty() || !block(c.branches.back(), level + 1))
                            return false;
                    }
                    if (c.args.empty())
                        return false;
                } else {
                    if (!take("("))
                        return false;
                    if (!take(")")) {
                        do {
                            c.args.push_back(word());
                            if (c.args.back().empty() || c.args.size() > 16)
                                return false;
                        } while (take(","));
                        if (!take(")"))
                            return false;
                    }
                    if (!take(";"))
                        return false;
                }
                body.push_back(std::move(c));
            }
            return true;
        }
        bool parse() {
            for (;;) {
                space();
                if (input.empty())
                    return true;
                string kind = word();
                if (kind == "#include") {
                    string name = resourceName(word());
                    if (!program.compile(name, depth + 1))
                        return false;
                    continue;
                }
                auto name = word();
                if (name.empty() || program.functions.count(name))
                    return false;
                if (kind == "chapter") {
                    if (name != "main" || program.chapter)
                        return false;
                    program.chapter = true;
                } else if (kind != "function" || !take("(") || !take(")"))
                    return false;
                if (!block(program.functions[name], 0))
                    return false;
            }
        }
    };
    bool compile(const string &key, unsigned depth = 0) {
        if (depth > 32 || included.size() > 256 || !key.ends_with(".nss") ||
            !ocha_valid_path(key.c_str()) || !included.insert(key).second) {
            error = "无效或循环的 NSS 包含路径 " + key;
            return false;
        }
        auto raw = read(key, 1u << 20);
        total += raw.size();
        if (raw.empty() || total > 8u << 20 || memchr(raw.data(), 0, raw.size())) {
            error = "NSS 文件缺失或无法读取 " + key;
            return false;
        }
        string_view source((const char *)raw.data(), raw.size());
        if (source.starts_with("\xef\xbb\xbf"))
            source.remove_prefix(3);
        Parser parser{*this, source, depth};
        if (!parser.parse()) {
            if (error.empty())
                error = key + " 在偏移 " + to_string(source.size() - parser.input.size()) +
                        " 含有未支持的语法";
            return false;
        }
        return true;
    }
};
struct Box {
    int x = 0, y = 0, w = 0, h = 0;
    bool hit(float a, float b) const { return a >= x && a < x + w && b >= y && b < y + h; }
    Box clip(Box b) const {
        int left = max(x, b.x), top = max(y, b.y);
        return {left, top, max(0, min(x + w, b.x + b.w) - left),
                max(0, min(y + h, b.y + b.h) - top)};
    }
};
struct Node {
    enum Kind { Group, Color, Window, Choice } kind = Group;
    Box box;
    int z = 0;
    u32 rgb = 0, order = 0;
    float opacity = 1;
};
struct Draw {
    Box bounds;
    int z;
    u32 rgb, order;
    float opacity;
};
struct Tween {
    string name;
    float duration = 0, elapsed = 0, alpha = 1, to = 1;
    int x = 0, y = 0, tx = 0, ty = 0;
};
struct Machine {
    enum State { Running, Key, Selecting, Animating, Done, Failed } state = Running;
    const Program *program = nullptr;
    struct Frame {
        const vector<Command> *body;
        size_t at = 0;
    };
    vector<Frame> calls;
    map<string, Node> nodes;
    map<string, string> aliases;
    vector<Tween> tweens;
    const Command *selection = nullptr;
    int focus = -1;
    u32 work = 0;
    string error;
    static string parent(const string &name) {
        auto i = name.rfind('/');
        return i == name.npos ? "" : name.substr(0, i);
    }
    static bool integer(string_view s, int &out) {
        if (s.empty())
            return false;
        auto [p, err] = from_chars(s.data(), s.data() + s.size(), out);
        return err == errc() && p == s.data() + s.size() && out >= -32768 && out <= 65535;
    }
    static bool color(string name, u32 &rgb) {
        static const map<string, u32> colors = {{"red", 0xff},       {"blue", 0xff0000},
                                                {"green", 0x008000}, {"white", 0xffffff},
                                                {"black", 0},        {"yellow", 0xffff}};
        auto it = colors.find(lower(name));
        if (it == colors.end())
            return false;
        rgb = it->second;
        return true;
    }
    bool create(const Command &c) {
        auto &a = c.args;
        if (a.empty() || nodes.size() >= 512 || !ocha_valid_path(a[0].c_str()) || nodes.count(a[0]))
            return false;
        Node n;
        n.order = work;
        if (c.fn == "CreateName" || c.fn == "CreateChoice") {
            if (a.size() != 1)
                return false;
            n.kind = c.fn == "CreateChoice" ? Node::Choice : Node::Group;
        } else {
            if (a.size() != 7 || !integer(a[1], n.z) || !integer(a[4], n.box.w) ||
                !integer(a[5], n.box.h) || n.box.w <= 0 || n.box.h <= 0)
                return false;
            if (a[2] == "center")
                n.box.x = (1280 - n.box.w) / 2;
            else if (!integer(a[2], n.box.x))
                return false;
            if (a[3] == "middle")
                n.box.y = (720 - n.box.h) / 2;
            else if (!integer(a[3], n.box.y))
                return false;
            if (c.fn == "CreateWindow") {
                if (a[6] != "false")
                    return false;
                n.kind = Node::Window;
            } else {
                if (!color(a[6], n.rgb))
                    return false;
                n.kind = Node::Color;
            }
        }
        nodes.emplace(a[0], n);
        return true;
    }
    bool animate(const Command &c) {
        auto &a = c.args;
        bool move = c.fn == "Move";
        int duration;
        if (a.size() != (move ? 6 : 5) || !integer(a[1], duration) || duration < 0 ||
            a[a.size() - 2] != "null" || a.back() != "true")
            return false;
        vector<string> names;
        if (a[0] == "@*") {
            for (auto &[alias, name] : aliases)
                names.push_back(name);
        } else if (a[0].starts_with("@")) {
            auto alias = aliases.find(a[0].substr(1));
            if (alias == aliases.end())
                return false;
            names.push_back(alias->second);
        } else
            names.push_back(a[0]);
        if (names.empty())
            return false;
        for (auto &name : names) {
            if (!nodes.count(name))
                return false;
            auto &node = nodes.at(name);
            Tween t{name, float(duration)};
            t.alpha = t.to = node.opacity;
            t.x = t.tx = node.box.x;
            t.y = t.ty = node.box.y;
            if (move) {
                auto axis = [](string_view v, int &dst) {
                    bool relative = v.starts_with("@");
                    if (relative)
                        v.remove_prefix(1);
                    int n;
                    if (!integer(v, n))
                        return false;
                    dst = relative ? dst + n : n;
                    return dst >= -65536 && dst <= 65536;
                };
                if (!axis(a[2], t.tx) || !axis(a[3], t.ty))
                    return false;
            } else {
                int target;
                if (!integer(a[2], target) || target < 0 || target > 1000)
                    return false;
                t.to = target / 1000.f;
            }
            if (!duration) {
                node.box.x = t.tx;
                node.box.y = t.ty;
                node.opacity = t.to;
            } else
                tweens.push_back(std::move(t));
        }
        if (duration)
            state = Animating;
        return true;
    }
    bool execute(const Command &c) {
        auto &a = c.args;
        if (c.fn == "CreateName" || c.fn == "CreateColor" || c.fn == "CreateWindow" ||
            c.fn == "CreateChoice")
            return create(c);
        if (c.fn == "Fade" || c.fn == "Move")
            return animate(c);
        if (c.fn == "Delete" && a.size() == 1) {
            if (!nodes.count(a[0]))
                return false;
            auto path = a[0] + "/";
            erase_if(nodes, [&](const auto &entry) {
                return entry.first == a[0] || entry.first.starts_with(path);
            });
            erase_if(aliases, [&](const auto &entry) { return !nodes.count(entry.second); });
        } else if (c.fn == "SetAlias" && a.size() == 2 && nodes.count(a[0]))
            aliases[a[1]] = a[0];
        else if (c.fn == "select") {
            for (auto &name : a)
                if (!nodes.count(name) || nodes.at(name).kind != Node::Choice)
                    return false;
            selection = &c;
            focus = -1;
            state = Selecting;
        } else if (a.empty() && c.fn == "WaitKey")
            state = Key;
        else if (a.empty() && c.fn == "Exit")
            state = Done;
        else if (a.empty() && program->functions.count(c.fn))
            calls.push_back({&program->functions.at(c.fn)});
        else
            return false;
        return true;
    }
    bool run() {
        while (state == Running) {
            if (calls.empty()) {
                state = Done;
                return true;
            }
            if (calls.size() > 64 || work >= 100000) {
                error = "NSS 调用栈或指令数超限";
                state = Failed;
                return false;
            }
            auto &frame = calls.back();
            if (frame.at == frame.body->size()) {
                calls.pop_back();
                continue;
            }
            auto &command = frame.body->at(frame.at++);
            ++work;
            if (!execute(command)) {
                error = "NSS 未支持的命令或无效参数 " + command.fn;
                state = Failed;
                return false;
            }
        }
        return state != Failed;
    }
    bool start(const Program &p) {
        if (!p.chapter || !p.functions.count("main"))
            return false;
        program = &p;
        calls.push_back({&p.functions.at("main")});
        return run();
    }
    bool advance(float ms) {
        if (state != Animating)
            return false;
        bool pending = false;
        for (auto &t : tweens) {
            t.elapsed = min(t.duration, t.elapsed + ms);
            float a = t.elapsed / t.duration;
            auto &n = nodes.at(t.name);
            n.opacity = t.alpha + (t.to - t.alpha) * a;
            n.box.x = int(lround(t.x + (t.tx - t.x) * a));
            n.box.y = int(lround(t.y + (t.ty - t.y) * a));
            pending |= t.elapsed < t.duration;
        }
        if (!pending) {
            tweens.clear();
            state = Running;
            return run();
        }
        return true;
    }
    bool confirm(int pick = -1) {
        if (state == Selecting) {
            if (pick < 0 || size_t(pick) >= selection->args.size())
                return false;
            calls.push_back({&selection->branches[pick]});
            selection = nullptr;
            focus = -1;
        } else if (state != Key)
            return false;
        state = Running;
        return run();
    }
    Draw geometry(const string &name, const Node &n) const {
        Draw d{n.box, n.z, n.rgb, n.order, n.opacity};
        Box clip{0, 0, 1280, 720};
        for (string key = parent(name); !key.empty(); key = parent(key)) {
            auto found = nodes.find(key);
            if (found == nodes.end())
                continue;
            auto &node = found->second;
            d.bounds.x += node.box.x;
            d.bounds.y += node.box.y;
            d.opacity *= node.opacity;
            if (node.kind == Node::Window)
                d.bounds = d.bounds.clip(node.box);
        }
        d.bounds = d.bounds.clip(clip);
        return d;
    }
    int hit(float x, float y) const {
        if (state != Selecting)
            return -1;
        for (size_t i = 0; i < selection->args.size(); ++i) {
            auto root = selection->args[i] + "/MouseUsual";
            for (auto &[name, n] : nodes)
                if (n.kind == Node::Color && parent(name) == root &&
                    geometry(name, n).bounds.hit(x, y))
                    return int(i);
        }
        return -1;
    }
    vector<Draw> layers() const {
        vector<Draw> result;
        for (auto &[name, n] : nodes) {
            if (n.kind != Node::Color)
                continue;
            auto d = geometry(name, n);
            if (state == Selecting && focus >= 0) {
                auto base = selection->args[focus] + "/";
                if (name.starts_with(base + "MouseOver/"))
                    d.opacity = 1;
                if (name.starts_with(base + "MouseUsual/"))
                    d.opacity = 0;
            }
            if (d.bounds.w && d.bounds.h && d.opacity > 0)
                result.push_back(d);
        }
        sort(result.begin(), result.end(), [](const Draw &a, const Draw &b) {
            return a.z == b.z ? a.order < b.order : a.z < b.z;
        });
        return result;
    }
    bool validate(unsigned &remaining, unsigned depth = 0) {
        while (remaining && depth < 32) {
            --remaining;
            if (state == Done)
                return true;
            if (state == Selecting) {
                for (size_t i = 0; i < selection->args.size(); ++i) {
                    Machine branch = *this;
                    if (!branch.confirm(int(i)) || !branch.validate(remaining, depth + 1)) {
                        error = branch.error;
                        return false;
                    }
                }
                return true;
            }
            if (state == Animating) {
                if (!advance(65536))
                    return false;
            } else if (!confirm())
                return false;
        }
        return false;
    }
};
} // namespace nitroplus
