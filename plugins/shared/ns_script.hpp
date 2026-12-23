#pragma once
#include "archive_resources.hpp"
#include "story.hpp"
#include "nsa.hpp"

namespace ocha::playback {
namespace {
struct NSLanguage : Story {
    static bool mount(Resources &arc, ocha_session h, const string &selected, string &entry) {
        if (!safeRel(selected) || !lower(selected).ends_with("nscript.dat"))
            return false;
        string root = string(ocha_data_dir(h)) + "/";
        string base = dirOf(selected);
        string full = root + selected;
        u64 sz = fileSize(full);
        if (!sz || sz > (16u << 20))
            return false;
        Bytes decoded(static_cast<size_t>(sz));
        if (runtime::readFileAt(full.c_str(), 0, decoded.data(), u32(sz)) != int(sz))
            return false;
        for (auto &b : decoded)
            b ^= 0x84;
        string text(reinterpret_cast<const char *>(decoded.data()), decoded.size());
        if (lower(text).find("*start") == string::npos)
            return false;
        string key = resourceName(selected);
        Entry scriptEntry{full, 0, u32(sz)};
        scriptEntry.unpack = [decoded = std::move(decoded)] { return decoded; };
        arc.files.insert_or_assign(key, std::move(scriptEntry));
        for (const auto &path : siblingArchives(h, base, ".nsa"))
            mountNsa(arc, base, root + path);
        entry = key;
        return true;
    }
    static void mountNsa(Resources &arc, const string &base, const string &path) {
        pack::MountedPack pack;
        if (!pack::mountArchive<pack::mountNsa>(path.c_str(), pack)) return;
        for (const auto &item : pack.entries) {
            if (arc.files.size() >= 200000) return;
            string name = resourceName(decode(Bytes(item.name.begin(), item.name.end())));
            if (!safeRel(name) || item.offset > UINT32_MAX || item.size > UINT32_MAX) continue;
            arc.files.try_emplace(base + name, Entry{path, u32(item.offset), u32(item.size)});
        }
    }
    static void mountLoose(Resources &arc, const string &entry) {
        const string base = dirOf(entry);
        vector<string> archives;
        for (const auto &[key, file] : arc.files)
            if (key.ends_with(".nsa") && dirOf(key) == base)
                archives.push_back(key);
        if (archives.size() > 128) return;
        sort(archives.begin(), archives.end());
        for (const auto &key : archives)
            mountNsa(arc, base, arc.files.at(key).path);
    }
    struct Loop {
        string variable;
        int limit, step;
        size_t address;
    };
    vector<Loop> loops;
    vector<pair<int, Choice>> buttons;
    string selectionVar;
    bool appendLine(const string &raw) override {
        string line = trim(raw);
        if (line.starts_with(";mode")) {
            int w = int(number(line.substr(5)));
            if (w == 320 || w == 400 || w == 640 || w == 800 || w == 1024) {
                width = w;
                height = w * 3 / 4;
            }
        }
        if (line.empty() || line[0] == ';') return true;
        if (line[0] == '`' || u8(line[0]) >= 128 || line.ends_with('\\') || line.ends_with('@'))
            return Story::appendLine(line);
        bool quoted = false;
        size_t start = 0;
        for (size_t i = 0; i < line.size(); ++i) {
            if (line[i] == '"') quoted = !quoted;
            else if (!quoted && (line[i] == ':' || line[i] == ';')) {
                if (i > start) lines.push_back(trim(line.substr(start, i - start)));
                if (lines.size() >= 100000) return false;
                if (line[i] == ';') return true;
                start = i + 1;
            }
        }
        if (start < line.size()) lines.push_back(trim(line.substr(start)));
        return true;
    }
    bool compile(const string &content) override {
        string combined = content;
        if (arc && (currentFile.ends_with("0.txt") || currentFile.ends_with("00.txt"))) {
            string base = dirOf(currentFile);
            bool padded = currentFile.ends_with("00.txt");
            for (int i = 1; i < 100; ++i) {
                auto path = base + (padded && i < 10 ? "0" : "") + to_string(i) + ".txt";
                if (!arc->files.count(path)) continue;
                auto src = decode(arc->read(path, 8u << 20));
                if (combined.size() + src.size() > (16u << 20)) return false;
                combined += "\n" + src;
            }
        }
        return Story::compile(combined);
    }
    void indexLine(const string &l, size_t i) override {
        if (l.starts_with("*")) labels[labelName(l)] = i + 1;
        if (l.starts_with("numalias ") || l.starts_with("stralias ")) {
            string v = l.substr(9);
            auto comma = v.find(',');
            if (comma != string::npos) {
                v[comma] = '=';
                story_extra::assignVar(vars, v);
            }
        }
    }
    string initialLabel() const override { return "start"; }
    string expand(const string &line) const {
        string out;
        for (size_t i = 0; i < line.size();) {
            if ((line[i] != '%' && line[i] != '$') || i + 1 == line.size() || !isdigit(u8(line[i+1]))) {
                out += line[i++];
                continue;
            }
            size_t start = i++;
            while (i < line.size() && isdigit(u8(line[i]))) ++i;
            auto key = line.substr(start, i - start);
            if (auto it = vars.find(key); it != vars.end()) out += it->second;
            else if (key[0] == '%') out += '0';
            if (out.size() > 65536) return {};
        }
        return out;
    }
    float num(const string &v) const {
        string result;
        return story_extra::Expression{vars, v}.read(result) ? number(result) : number(v);
    }
    void selectTarget(const string &target) override {
        if (target[0] == '=') {
            vars[selectionVar] = target.substr(1);
            buttons.clear();
        } else if (target[0] == '>') {
            if (remember()) jump(target.substr(1));
        } else jump(target);
    }
    void execute(const string &input) override {
        string line = input;
        for (int depth = 0;; ++depth) {
            if (line.empty() || line[0] == '*' || line[0] == ';') return;
            auto op = lower(line.substr(0, line.find_first_of(" \t")));
            if (op != "if" && op != "notif") break;
            if (depth > 16) { failed = true; return; }
            story_extra::Expression expr{vars, string_view(line).substr(op.size())};
            auto value = expr.parse();
            if (!expr.valid || expr.pos == expr.src.size()) { failed = true; return; }
            if (story_extra::Expression::truth(value) == (op == "notif")) return;
            line = trim(string(expr.src.substr(expr.pos)));
        }
        auto i = line.find_first_of(" \t");
        string op = lower(line.substr(0, i));
        string rest = i == string::npos ? "" : trim(line.substr(i + 1));
        auto a = split(rest, ",");
        auto slot = [&] { return clamp(int(num(a[0])), 0, 4095); };
        if (op == "end" || op == "reset") {
            ended = true;
        } else if (op == "bg" && !a.empty()) {
            scene.background = resource(expand(a[0]));
            if (a.size() > 2) fade(num(a[2]));
        } else if (op == "print") {
            if (a.size() > 1) fade(num(a[1]));
        } else if ((op == "lsp" || op == "lsph" || op == "lsp2" || op == "lsph2") && a.size() >= 4) {
            string f = expand(a[1]);
            int id = slot();
            scene.remove(id);
            auto &sp = scene.sprites[id];
            sp.z = -id;
            sp.hidden = op.starts_with("lsph");
            if (f.starts_with(":") && f.find(';') != string::npos) {
                string prefix = f.substr(0, f.find(';'));
                auto slash = prefix.find('/');
                if (slash != string::npos) {
                    auto meta = split(prefix.substr(slash + 1), ",");
                    if (!meta.empty()) sp.cells = unsigned(clamp(number(meta[0]), 1.f, 1024.f));
                    if (meta.size() >= 3) {
                        sp.interval = unsigned(clamp(number(meta[1]), 0.f, 60000.f));
                        sp.loop = unsigned(clamp(number(meta[2]), 0.f, 3.f));
                    }
                }
                f.erase(0, f.find(';') + 1);
            }
            sp.file = resource(f);
            sp.x = num(a[2]);
            sp.y = num(a[3]);
            if (op.ends_with("2")) {
                if (a.size() < 7) { failed = true; return; }
                sp.anchorX = sp.anchorY = .5f;
                float x = num(a[4]), y = num(a[5]);
                sp.scaleX = fabsf(x) / 100;
                sp.scaleY = fabsf(y) / 100;
                sp.flip = x < 0;
                sp.flipY = y < 0;
                sp.rotation = num(a[6]);
                if (a.size() > 7) sp.alpha = clamp(num(a[7]) / 255.f, 0.f, 1.f);
            } else if (a.size() > 4) sp.alpha = clamp(num(a[4]) / 255.f, 0.f, 1.f);
        } else if ((op == "msp" || op == "amsp") && a.size() >= 3) {
            if (!scene.sprites.count(slot())) return;
            auto &s = scene.sprites.at(slot());
            bool delta = op == "msp";
            s.x = (delta ? s.x : 0) + num(a[1]);
            s.y = (delta ? s.y : 0) + num(a[2]);
            if (a.size() > 3) s.alpha = clamp((delta ? s.alpha : 0.f) + num(a[3]) / 255.f, 0.f, 1.f);
        } else if ((op == "vsp" || op == "cell") && a.size() >= 2) {
            if (!scene.sprites.count(slot())) return;
            auto &s = scene.sprites.at(slot());
            if (op == "vsp") s.hidden = !num(a[1]);
            else {
                s.cell = unsigned(clamp(num(a[1]), 0.f, float(s.cells - 1)));
                s.interval = 0;
            }
        } else if (op == "csp" && !a.empty()) {
            if (num(a[0]) == -1) scene.sprites.clear();
            else scene.remove(slot());
        } else if ((op == "select" || op == "selgosub") && a.size() >= 2) {
            for (size_t j = 0; j + 1 < a.size(); j += 2)
                option(expand(a[j]), (op == "selgosub" ? ">" : "") + a[j + 1]);
        } else if (op == "selnum" && a.size() > 1) {
            selectionVar = lower(a[0]);
            for (size_t j = 1; j < a.size(); ++j)
                option(expand(a[j]), "=" + to_string(j - 1));
        } else if (op == "btndef" || op == "btnclear") {
            buttons.clear();
        } else if (op == "btn" && a.size() >= 5) {
            if (buttons.size() >= 64) { failed = true; return; }
            float sx = 1280.f / width, sy = 720.f / height;
            if (num(a[3]) > 0 && num(a[4]) > 0)
                buttons.emplace_back(int(num(a[0])), Choice{"", int(buttons.size() + 1),
                    num(a[1])*sx, num(a[2])*sy, num(a[3])*sx, num(a[4])*sy});
        } else if (op == "btnwait" && !a.empty()) {
            selectionVar = lower(a[0]);
            if (buttons.empty()) { failed = true; return; }
            for (const auto &[id, rect] : buttons) {
                choices.push_back(rect);
                targets.push_back("=" + to_string(id));
            }
        } else if (op == "goto" && !a.empty()) jump(a[0]);
        else if (op == "bgm" && !a.empty()) scene.music = resource(expand(a[0]), true);
        else if (op == "bgmstop") scene.music.clear();
        else if (op == "dwave" && a.size() >= 2) scene.effect = resource(expand(a[1]), true);
        else if (op == "dwavestop") { scene.stopEffect = true; scene.effect.clear(); }
        else if (op == "quake" && a.size() >= 2) shake(num(a[1]), num(a[0]), num(a[0]));
        else if (op == "inc" || op == "dec") {
            failed = !story_extra::assignVar(vars, rest + (op == "inc" ? "++" : "--"));
        } else if ((op == "mov" || op == "add" || op == "sub" || op == "mul" || op == "div" ||
                    op == "mod") && a.size() >= 2) {
            string calc = op == "mov" ? "=" : op == "add" ? "+=" : op == "sub" ? "-=" :
                          op == "mul" ? "*=" : op == "div" ? "/=" : "%=";
            failed = !story_extra::assignVar(vars, a[0] + calc + rest.substr(rest.find(',') + 1));
            if (!failed && a[0].starts_with("%"))
                vars[a[0]] = to_string(int(number(vars[a[0]])));
        } else if (op == "gosub" && !a.empty()) {
            if (remember()) jump(a[0]);
        } else if (op == "return") returnFromCall();
        else if (op == "for") {
            auto to = lower(rest).find(" to ");
            auto eq = rest.find('=');
            auto step = lower(rest).find(" step ");
            if (to == string::npos || eq >= to || step < to || loops.size() >= 32 ||
                !story_extra::assignVar(vars, rest.substr(0, to))) { failed = true; return; }
            Loop loop{lower(trim(rest.substr(0, eq))), int(num(rest.substr(to + 4, step - to - 4))),
                      step == string::npos ? 1 : int(num(rest.substr(step + 6))), pc};
            if (!loop.step) { failed = true; return; }
            if (loop.step > 0 ? num(loop.variable) <= loop.limit : num(loop.variable) >= loop.limit)
                loops.push_back(loop);
            else {
                int depth = 1;
                while (pc < lines.size() && depth) {
                    auto cmd = lower(lines[pc++]);
                    if (cmd.starts_with("for ")) ++depth;
                    else if (cmd == "next") --depth;
                }
                if (depth) failed = true;
            }
        } else if (op == "next" && !loops.empty()) {
            auto &l = loops.back();
            int v = int(num(l.variable)) + l.step;
            vars[l.variable] = to_string(v);
            if (l.step > 0 ? v <= l.limit : v >= l.limit) pc = l.address;
            else loops.pop_back();
        } else if (line.ends_with("\\") || line.ends_with("@") || line[0] == '`' ||
                   u8(line[0]) >= 128) {
            if (line[0] == '`') line.erase(0, 1);
            if (line.ends_with("\\") || line.ends_with("@")) line.pop_back();
            say(expand(line));
        } else failed = true;
    }
};
} // namespace
} // namespace ocha::playback
