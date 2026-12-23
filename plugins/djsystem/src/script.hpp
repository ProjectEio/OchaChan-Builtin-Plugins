#pragma once
#include "media.hpp"
#include <cstdlib>
#include <cmath>
#include <optional>
namespace djsystem {

enum class Kind { Graphic, Object, Sound, Text, Variable };
enum class Op {
    SetImage,
    SetText,
    SetSound,
    SetVar,
    AddVar,
    Flag,
    Episode,
    Scene,
    Display,
    Hide,
    FadeIn,
    FadeOut,
    FadeInAt,
    Wipe,
    Load,
    Queue,
    Run,
    ClearObjects,
    Open,
    Close,
    Say,
    Text,
    Scroll,
    Music,
    StopMusic,
    WaitMusic,
    Wave,
    StopWave,
    Wait,
    Select,
    Jump,
    File,
    End
};

enum class Motion { FadeIn, FadeOut, Relative, Absolute };
struct Instruction {
    Op op{};
    unsigned line = 0;
    int slot = -1, group = 0, number = 0, duration = 0, z = 0;
    optional<int> x, y;
    int x2 = 0, y2 = 0;
    bool flag = false, release = false;
    string data, text, name;
    Motion motion = Motion::FadeIn;
    vector<string> options;
    vector<size_t> targets;
};
struct Fields {
    vector<string> words;
    string op;
    bool ok = true;
    bool parse(string_view input) {
        while (true) {
            auto at = input.find_first_not_of(" \t");
            if (at == input.npos)
                break;
            input.remove_prefix(at);
            if (input.starts_with("//"))
                break;
            if (words.size() >= 35)
                return false;
            if (input.front() == '"') {
                input.remove_prefix(1);
                auto end = input.find('"');
                if (end == input.npos)
                    return false;
                words.emplace_back(input.substr(0, end));
                input.remove_prefix(end + 1);
                if (!input.empty() && input.front() != ' ' && input.front() != '\t')
                    return false;
            } else {
                auto end = input.find_first_of(" \t");
                words.emplace_back(input.substr(0, end));
                if (end == input.npos)
                    break;
                input.remove_prefix(end);
            }
        }
        if (words.empty())
            return true;
        op = lower(words[0]);
        return op.starts_with('#');
    }
    size_t count() const { return words.size() - 1; }
    const string &get(size_t i) {
        if (i >= words.size()) {
            ok = false;
            return op;
        }
        return words[i];
    }
    string key(size_t i) { return lower(get(i)); }
    int number(size_t i, int lo = 0, int hi = 1000000) {
        const auto &word = get(i);
        int value = 0;
        auto end = word.data() + word.size();
        auto result = from_chars(word.data(), end, value);
        if (result.ec != errc() || result.ptr != end || value < lo || value > hi) {
            ok = false;
            return 0;
        }
        return value;
    }
    bool boolean(size_t i) {
        auto v = key(i);
        if (v == "true")
            return true;
        if (v != "false")
            ok = false;
        return false;
    }
    optional<int> position(size_t i, bool allowNull = false) {
        auto s = key(i);
        if (allowNull && s == "null")
            return {};
        auto at = s.find('.');
        if (at != s.npos) {
            if (at + 1 == s.size() || s.find_first_not_of("0", at + 1) != s.npos)
                ok = false;
            s.resize(at);
        }
        int v = 0;
        auto r = from_chars(s.data(), s.data() + s.size(), v);
        if (r.ec != errc() || r.ptr != s.data() + s.size() || v < -32768 || v > 32768) {
            ok = false;
            return {};
        }
        return v;
    }
    static string lines(string s) {
        for (size_t i = 0; (i = s.find("\\n", i)) != s.npos; ++i)
            s.replace(i, 2, "\n");
        return s;
    }
};

struct Program : Assets {
    bool load() { return compileUnits() && link(); }
    map<string, int> symbols;
    vector<Kind> types;
    vector<Instruction> code;
    map<string, bool> references;
    string first;
    unsigned units = 0;
    struct Selection {
        size_t start;
        int id;
        vector<size_t> exits;
        size_t count = 0;
    };
    int slot(const string &key, Kind kind) const {
        auto it = symbols.find(key);
        if (it == symbols.end() || types[it->second] != kind)
            return -1;
        return it->second;
    }
    bool declare(Fields &f) {
        if (f.op == "#first_exe_scr") {
            if (f.count() != 1 || !first.empty())
                return false;
            first = member(f.get(1));
            return first.ends_with(".spt") && first != "init.spt";
        }
        if (f.op != "#create_data" || f.count() != 2 || !first.empty() || types.size() >= 4096)
            return false;
        auto name = member(f.get(2)), kind = f.key(1);
        if (name.empty() || !symbols.emplace(name, int(types.size())).second)
            return false;
        if (kind == "graphic")
            types.push_back(Kind::Graphic);
        else if (kind == "object")
            types.push_back(Kind::Object);
        else if (kind == "sound")
            types.push_back(Kind::Sound);
        else if (kind == "textarea")
            types.push_back(Kind::Text);
        else if (kind == "var")
            types.push_back(Kind::Variable);
        else
            return false;
        return true;
    }
    bool compile(Fields &f, Instruction &cmd) {
        const auto &op = f.op;
        auto n = f.count();
        auto bind = [&](size_t i, Kind kind) {
            cmd.slot = slot(f.key(i), kind);
            return cmd.slot >= 0;
        };
        auto asset = [&](size_t i, bool visual) {
            cmd.data = member(f.get(i));
            if (cmd.data.empty())
                return false;
            auto [it, inserted] = references.emplace(cmd.data, visual);
            return inserted || it->second == visual;
        };
        auto at = [&](size_t i, bool nullable = false) {
            cmd.x = f.position(i, nullable);
            cmd.y = f.position(i + 1, nullable);
            cmd.z = f.number(i + 2, -65535, 65535);
        };
        if (op == "#setdata") {
            auto k = f.key(1);
            if (k == "var") {
                if (n != 3 || !bind(2, Kind::Variable))
                    return false;
                cmd.op = Op::SetVar;
                cmd.number = f.number(3, INT_MIN, INT_MAX);
            } else if (k == "sound" || k == "graphic") {
                bool graphic = k == "graphic";
                if (n != 4 || !bind(2, graphic ? Kind::Graphic : Kind::Sound) || !asset(3, graphic))
                    return false;
                cmd.op = graphic ? Op::SetImage : Op::SetSound;
                cmd.flag = f.boolean(4);
            } else if (k == "object") {
                if (n != 8 || !bind(2, Kind::Object) || !asset(3, true) || f.number(4) != 0 ||
                    f.key(5) != "loop" || f.number(6) != 0 || f.number(7) != 0)
                    return false;
                cmd.op = Op::SetImage;
                cmd.flag = f.boolean(8);
            } else if (k == "textarea") {
                if (n != 6 || !bind(2, Kind::Text))
                    return false;
                cmd.op = Op::SetText;
                cmd.group = f.number(3, 0, 255);
                cmd.text = Fields::lines(f.get(4));
                cmd.number = f.number(5, 1, 256);
                cmd.flag = f.boolean(6);
            } else
                return false;
        } else if (op == "#loaddata") {
            if (n != 2 || f.key(1) != "object" || !bind(2, Kind::Object))
                return false;
            cmd.op = Op::Load;
        } else if (op == "#changeepisode" || op == "#changescene") {
            if (n != 1)
                return false;
            cmd.op = op == "#changeepisode" ? Op::Episode : Op::Scene;
            cmd.number = f.number(1);
        } else if (op == "#addvar") {
            if (n != 2 || !bind(1, Kind::Variable))
                return false;
            cmd.op = Op::AddVar;
            cmd.number = f.number(2, INT_MIN, INT_MAX);
        } else if (op == "#flgonvar") {
            if (n != 2 || f.key(1) != "cg")
                return false;
            cmd.op = Op::Flag;
            cmd.number = f.number(2, 0, 65535);
        } else if (op == "#graphicdisp") {
            if ((n != 4 && n != 5) || !bind(1, Kind::Graphic))
                return false;
            cmd.op = Op::Display;
            at(2, true);
            cmd.flag = n == 5 && f.boolean(5);
        } else if (op == "#graphichide" || op == "#texthide") {
            if ((n != 1 && n != 2) || !bind(1, op == "#graphichide" ? Kind::Graphic : Kind::Text))
                return false;
            cmd.op = Op::Hide;
            cmd.release = n == 2 && f.boolean(2);
        } else if (op == "#fadein" || op == "#fadeout" || op == "#fadein2") {
            bool extended = op == "#fadein2";
            if ((extended ? n != 7 : (n != 3 && n != 4)) || f.key(1) != "graphic" ||
                !bind(2, Kind::Graphic))
                return false;
            cmd.op = extended ? Op::FadeInAt : op == "#fadein" ? Op::FadeIn : Op::FadeOut;
            if (extended)
                at(3);
            cmd.duration = f.number(extended ? 6 : 3, 0, 600000);
            cmd.flag = extended ? f.boolean(7) : n == 4 && f.boolean(4);
        } else if (op == "#wipe") {
            if (n != 5 || !bind(1, Kind::Graphic) || f.key(2) != "blind_wave2")
                return false;
            cmd.op = Op::Wipe;
            cmd.number = f.number(3, 1, 8192);
            cmd.duration = f.number(4, 0, 600000);
            cmd.release = f.boolean(5);
        } else if (op == "#objectallfadeout") {
            if (n != 2)
                return false;
            cmd.op = Op::ClearObjects;
            cmd.duration = f.number(1, 0, 600000);
            cmd.release = f.boolean(2);
        } else if (op == "#addobjectbuf") {
            if (!bind(1, Kind::Object))
                return false;
            cmd.op = Op::Queue;
            cmd.group = f.number(2, 0, 255);
            auto motion = f.key(3);
            if (motion == "fade_in" && n == 7) {
                at(4);
                cmd.motion = Motion::FadeIn;
            } else if (motion == "fade_out" && n == 4)
                cmd.motion = Motion::FadeOut;
            else if (motion == "fade_move_in" && n == 10) {
                auto mode = f.key(4);
                if (mode != "abs" && mode != "rel")
                    return false;
                cmd.motion = mode == "abs" ? Motion::Absolute : Motion::Relative;
                at(5);
                cmd.x2 = f.position(8).value_or(0);
                cmd.y2 = f.position(9).value_or(0);
            } else
                return false;
            cmd.duration = f.number(n, 0, 600000);
        } else if (op == "#startobjectproc_wait") {
            if (n != 2 || !bind(1, Kind::Object))
                return false;
            cmd.op = Op::Run;
            cmd.group = f.number(2, 0, 255);
        } else if (op == "#msgwndopen" || op == "#msgwndclose") {
            if (n != 1)
                return false;
            cmd.op = op == "#msgwndopen" ? Op::Open : Op::Close;
            cmd.duration = f.number(1, 0, 600000);
        } else if (op == "#msgdisp") {
            if (n != 2 && n != 3)
                return false;
            cmd.op = Op::Say;
            cmd.name = f.key(1) == "null" ? "" : f.get(1);
            cmd.text = Fields::lines(f.get(2));
            if (cmd.text.empty() || (n == 3 && f.key(3) != "null" && !asset(3, false)))
                return false;
        } else if (op == "#textdisp") {
            if (n != 8 || !bind(1, Kind::Text))
                return false;
            cmd.op = Op::Text;
            cmd.x = f.position(2);
            cmd.y = f.position(3);
            cmd.x2 = f.position(4).value_or(0);
            cmd.y2 = f.position(5).value_or(0);
            cmd.z = f.number(6, -65535, 65535);
            if (cmd.x2 <= cmd.x || cmd.y2 <= cmd.y || f.position(7).value_or(-1) != 0)
                return false;
            cmd.flag = f.boolean(8);
        } else if (op == "#textscroll") {
            if (n != 2 || !bind(1, Kind::Text))
                return false;
            cmd.op = Op::Scroll;
            cmd.duration = f.number(2, 0, 60000);
        } else if (op == "#timewait") {
            if (n != 1 && n != 2)
                return false;
            cmd.op = Op::Wait;
            cmd.duration = f.number(1, 0, 3600000);
            cmd.flag = n == 2 && f.boolean(2);
        } else if (op == "#playbgm") {
            if ((n != 2 && n != 3) || f.key(2) != "dshow" || !asset(1, false))
                return false;
            cmd.op = Op::Music;
            cmd.flag = n == 2 || f.boolean(3);
        } else if (op == "#stopbgm" || op == "#bgmwait") {
            if (n != 1 || f.key(1) != "dshow")
                return false;
            cmd.op = op == "#stopbgm" ? Op::StopMusic : Op::WaitMusic;
        } else if (op == "#playwave" || op == "#stopwave") {
            if (!bind(1, Kind::Sound) || n != (op == "#playwave" ? 3 : 2))
                return false;
            cmd.op = op == "#playwave" ? Op::Wave : Op::StopWave;
            cmd.flag = n == 3 && f.boolean(2);
            cmd.release = f.boolean(n);
        } else if (op == "#filechange") {
            if (n != 1)
                return false;
            cmd.op = Op::File;
            cmd.data = member(f.get(1));
            if (!cmd.data.ends_with(".spt"))
                return false;
        } else if (op == "#endscript") {
            if (n)
                return false;
            cmd.op = Op::End;
        } else
            return false;
        return f.ok;
    }

    bool unit(const string &file, bool init, string &next) {
        string source;
        if (!script(file, source))
            return false;
        string_view remaining = source;
        unsigned line = 0;
        bool terminal = false;
        vector<Selection> choices;
        auto invalid = [&]() {
            return fail("DJSYSTEM 剧本 " + file + " 第 " + to_string(line) + " 行指令或参数无效");
        };
        while (!remaining.empty()) {
            ++line;
            auto at = remaining.find('\n');
            auto row = remaining.substr(0, at);
            remaining.remove_prefix(at == remaining.npos ? remaining.size() : at + 1);
            Fields f;
            if (row.size() > 16384 || !f.parse(row))
                return invalid();
            if (f.words.empty())
                continue;
            if (init) {
                if (!declare(f))
                    return invalid();
                continue;
            }
            if (terminal || code.size() >= 250000)
                return invalid();
            Instruction c;
            c.line = line;
            auto n = f.count();
            if (!choices.empty() && !choices.back().count && f.op != "#selectbranch")
                return invalid();
            if (f.op == "#selectstart") {
                if (n < 3 || choices.size() >= 16 || f.number(1, 1, 16) != int(n - 2))
                    return invalid();
                c.op = Op::Select;
                for (size_t i = 3; i <= n; ++i) {
                    if (f.get(i).empty())
                        return invalid();
                    c.options.push_back(Fields::lines(f.get(i)));
                }
                c.targets.resize(n - 2);
                choices.push_back({code.size(), f.number(2), {}});
            } else if (f.op == "#selectbranch") {
                if (choices.empty() || n != 2)
                    return invalid();
                auto &group = choices.back();
                if (f.number(2) != group.id || f.number(1) != int(group.count + 1) ||
                    group.count >= code[group.start].targets.size())
                    return invalid();
                if (group.count) {
                    c.op = Op::Jump;
                    group.exits.push_back(code.size());
                    code.push_back(c);
                }
                code[group.start].targets[group.count++] = code.size();
                if (!f.ok)
                    return invalid();
                continue;
            } else if (f.op == "#selectend") {
                if (choices.empty() || n != 1)
                    return invalid();
                auto &group = choices.back();
                if (!f.ok || f.number(1) != group.id || !f.ok ||
                    group.count != code[group.start].targets.size())
                    return invalid();
                for (auto i : group.exits)
                    code[i].targets = {code.size()};
                choices.pop_back();
                continue;
            } else if (!compile(f, c))
                return invalid();
            if (!f.ok)
                return invalid();
            if (c.op == Op::End || c.op == Op::File) {
                if (!choices.empty())
                    return invalid();
                terminal = true;
                next = c.data;
            }
            code.push_back(std::move(c));
        }
        if (init) {
            next = first;
            return !first.empty() || fail("Init.spt 没有指定 #FIRST_EXE_SCR");
        }
        return (terminal && choices.empty()) || invalid();
    }
    bool compileUnits() {
        if (!files.contains("init.spt"))
            return fail("DJSYSTEM FILECMB 目录共 " + to_string(files.size()) +
                        " 个条目，缺少 Init.spt");
        string file;
        if (!unit("init.spt", true, file))
            return false;
        set<string> seen;
        while (!file.empty()) {
            auto here = file;
            if (units >= 4096 || !seen.insert(here).second)
                return fail("DJSYSTEM 切换剧本形成循环或文件过多");
            if (!unit(here, false, file))
                return false;
            ++units;
        }
        if (code.empty() || code.back().op != Op::End ||
            none_of(code.begin(), code.end(), [](const auto &c) { return c.op == Op::Say; }))
            return fail("DJSYSTEM 入口没有可操作的剧本");
        return true;
    }
    bool link() {
        for (const auto &[file, visual] : references)
            if (!check(file, visual))
                return false;
        for (auto key : {"messagewindow.dds", "selectwindow.dds", "titlebg.bmp"}) {
            if (files.contains(key) && !check(key, true))
                return false;
        }
        return true;
    }
};
} // namespace djsystem
