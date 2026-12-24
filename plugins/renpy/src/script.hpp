#pragma once
#include "archive_resources.hpp"
#include "story.hpp"
#include "rpa.hpp"

namespace ocha::playback {
namespace {
struct RenPy : Story {
    static bool mount(Resources &arc, ocha_session h, const string &selected, string &entry) {
        if (!safeRel(selected) || !lower(selected).ends_with(".rpa"))
            return false;
        string root = string(ocha_data_dir(h)) + "/";
        const auto paths = siblingArchives(h, dirOf(selected), ".rpa");
        bool any = false;
        for (const auto &path : paths)
            any |= rpa::mount(arc, root + path);
        if (!any)
            return false;
        for (auto cand : {"script.rpy", "game/script.rpy"})
            if (arc.find(cand)) {
                entry = cand;
                return true;
            }
        return false;
    }
    vector<size_t> indent;
    map<string, float> scales;
    map<string, string> characters;
    size_t pythonIndent = string::npos;

    bool compile(const string &content) override {
        indent.clear();
        scales.clear();
        characters.clear();
        pythonIndent = string::npos;
        // Ren'Py labels and declarations are global across source files. Keep a
        // deterministic order so that a saved route can be replayed after import.
        string combined = content;
        if (arc) {
            vector<string> files;
            auto base = dirOf(currentFile);
            for (const auto &[name, entry] : arc->files)
                if (name != currentFile && name.starts_with(base) && name.ends_with(".rpy") &&
                    !name.substr(base.size()).starts_with("tl/")) files.push_back(name);
            if (files.size() > 1024) return false;
            sort(files.begin(), files.end());
            for (auto &file : files) {
                auto src = decode(arc->read(file, 8u << 20));
                if (src.empty()) continue;
                if (combined.size() + src.size() > (16u << 20)) return false;
                combined += "\nreturn\n" + src;
            }
        }
        return Story::compile(combined);
    }
    bool appendLine(const string &raw) override {
        string line = trim(raw);
        if (line.empty() || line[0] == '#') return true;
        size_t depth = raw.find_first_not_of(" \t");
        if (depth > pythonIndent) return true;
        pythonIndent = string::npos;
        // Never execute embedded Python in the native reader.
        if (line == "python:" || line == "init python:" || line.starts_with("python hide:") ||
            line.starts_with("init ") || line.starts_with("screen ") || line.starts_with("transform ")) {
            pythonIndent = depth;
            return true;
        }
        indent.push_back(depth);
        lines.push_back(line);
        return true;
    }
    size_t afterBlock(size_t i) const {
        size_t j = i + 1;
        while (j < indent.size() && indent[j] > indent[i]) ++j;
        return j;
    }
    void selectTarget(const string &target) override {
        if (target.starts_with("@")) {
            pc = size_t(strtoul(target.c_str() + 1, nullptr, 10));
            return;
        }
        jump(target);
    }
    void indexLine(const string &l, size_t i) override {
        if (l.starts_with("label ") && l.size() > 6) {
            string name = l.substr(6);
            auto col = name.find_first_of("(:");
            if (col != string::npos)
                name.resize(col);
            labels[labelName(name)] = i + 1;
        } else if (l.starts_with("default ") || l.starts_with("define ")) {
            auto eq = l.find('=');
            if (eq == string::npos) return;
            auto body = trim(l.substr(eq + 1));
            if (!body.starts_with("Character(")) {
                auto stmt = trim(l.substr(l.find(' ') + 1));
                if (!vars.count(lower(trim(stmt.substr(0, stmt.find('='))))))
                    story_extra::assignVar(vars, stmt);
                return;
            }
            auto quote = body.find_first_of("\"'");
            if (quote == string::npos) return;
            auto end = body.find(body[quote], quote + 1);
            if (end != string::npos)
                characters[trim(l.substr(7, eq - 7))] = body.substr(quote + 1, end - quote - 1);
        } else if (l.starts_with("image ")) {
            auto eq = l.find('=');
            if (eq != string::npos) {
                string key = resourceName(trim(l.substr(6, eq - 6)));
                string val = unquote(l.substr(eq + 1));
                if (val.starts_with("im.FactorScale(") && val.ends_with(")")) {
                    auto comma = val.rfind(',');
                    if (comma == string::npos || comma <= 15) return;
                    scales[key] = clamp(number(val.substr(comma + 1)), .01f, 10.f);
                    val = unquote(val.substr(15, comma - 15));
                }
                if (!key.empty() && !val.empty())
                    images[key] = val;
            }
        }
    }
    void configure(ocha_session h, const Resources &arc, const string &entry, string &,
                   string &cover, string &) {
        const string root = rootPrefix(entry);
        const string roots[] = {root, ""};
        for (const auto &r : roots) {
            if (&r != &roots[0] && r == root)
                continue;
            for (const char *name : {"gui/main_menu", "game/gui/main_menu"}) {
                for (const char *ext : {".png", ".jpg", ".jpeg", ".webp"}) {
                    string cand = r + name + ext;
                    if (auto it = arc.files.find(cand);
                        it != arc.files.end() && !it->second.unpack && !it->second.offset &&
                        ocha_valid_path(cand.c_str())) {
                        cover = cand;
                        ocha_set(h, OCHA_FIELD_COVER, cover.c_str());
                        return;
                    }
                }
            }
        }
    }
    string initialLabel() const override { return "start"; }
    static bool menuItem(const string &s) {
        return s.size() > 3 && (s.front() == '"' || s.front() == '\'') && s.back() == ':';
    }
    string expand(const string &s) const { return story_extra::expand(vars, s, '[', ']'); }
    void transform(const vector<string> &a) {
        if (!scene.sprites.count(lastLayer)) return;
        auto s = scene.sprites.at(lastLayer);
        bool timed = a[0] == "linear" || a[0] == "ease" || a[0] == "easein" || a[0] == "easeout";
        for (size_t i = timed ? 2 : 0; i + 1 < a.size(); i += 2) {
            auto &k = a[i];
            float v = number(a[i + 1]);
            bool relative = a[i + 1].find('.') != string::npos;
            if (k == "xpos") s.x = relative ? width * v : v;
            if (k == "ypos") s.y = relative ? height * v : v;
            if (k == "xalign") { s.x = width * v; s.anchorX = v; }
            if (k == "yalign") { s.y = height * v; s.anchorY = v; }
            if (k == "xanchor") s.anchorX = v;
            if (k == "yanchor") s.anchorY = v;
            if (k == "xoffset") s.offsetX = v;
            if (k == "yoffset") s.offsetY = v;
            if (k == "alpha") s.alpha = clamp(v, 0.f, 1.f);
            if (k == "zoom") s.scale = clamp(v, .01f, 10.f);
            if (k == "xzoom") { s.scaleX = min(10.f, fabsf(v)); s.flip = v < 0; }
            if (k == "yzoom") { s.scaleY = min(10.f, fabsf(v)); s.flipY = v < 0; }
            if (k == "rotate") s.rotation = v;
        }
        if (timed)
            failed = !scene.animate(lastLayer, s, int(number(a[1]) * 1000), a[0] == "linear");
        else scene.sprites[lastLayer] = s;
    }
    void execute(const string &input) override {
        string line = input;
        if (line.empty() || line.starts_with("#") || line.starts_with("label ") ||
            line.starts_with("image ") || line.starts_with("default ") ||
            line.starts_with("define ") || line == "pass" || line == "pause" ||
            line.starts_with("pause ") || line.starts_with("show screen ") ||
            line.starts_with("hide screen "))
            return;
        if (line == "return" || line.starts_with("return ")) {
            returnFromCall();
            return;
        }
        if (line.starts_with("call ")) {
            auto name = line.substr(5);
            if (remember()) jump(name.substr(0, name.find_first_of(" (")));
            return;
        }
        if (line.starts_with("jump ")) {
            jump(line.substr(5));
            return;
        }
        if (line == "menu:" || (line.starts_with("menu ") && line.ends_with(":"))) {
            size_t end = afterBlock(pc - 1);
            while (pc < end) {
                const string &label = lines[pc];
                if (menuItem(label) && pc + 1 < end && indent[pc + 1] > indent[pc]) {
                    auto q = label.find(label[0], 1);
                    if (q == string::npos) { failed = true; return; }
                    auto suffix = trim(label.substr(q + 1, label.size() - q - 2));
                    if (suffix.empty() || (suffix.starts_with("if ") && evalSimpleCondition(suffix.substr(3))))
                        option(expand(label.substr(1, q - 1)), "@" + to_string(pc + 1));
                } else if (label.starts_with("\"") && label.ends_with("\"")) {
                    say(expand(unquote(label)));
                }
                pc = afterBlock(pc);
            }
            failed |= choices.empty();
            return;
        }
        if (menuItem(line)) {
            // A branch that falls through skips its sibling choices.
            auto depth = indent[pc - 1];
            pc = afterBlock(pc - 1);
            while (pc < lines.size() && indent[pc] == depth && menuItem(lines[pc]))
                pc = afterBlock(pc);
            return;
        }
        if (line.starts_with("if ") && line.ends_with(":")) {
            size_t branch = pc - 1;
            while (true) {
                const auto &header = lines[branch];
                auto first = header.find(' ');
                if (header == "else:" || (first != string::npos &&
                    evalSimpleCondition(header.substr(first + 1, header.size() - first - 2)))) {
                    pc = branch + 1;
                    break;
                }
                pc = afterBlock(branch);
                if (pc >= lines.size() || indent[pc] != indent[branch] ||
                    (!lines[pc].starts_with("elif ") && lines[pc] != "else:")) break;
                branch = pc;
            }
            return;
        }
        if (line.starts_with("elif ") || line == "else:") {
            pc = afterBlock(pc - 1);
            return;
        }
        auto with = line.rfind(" with ");
        if (with != string::npos && !line.ends_with("\"") && !line.ends_with("'")) {
            auto effect = line.substr(with + 6);
            if (effect == "sshake" || effect == "hpunch" || effect == "vpunch")
                shake(450, effect == "vpunch" ? 0 : 12, effect == "hpunch" ? 0 : 9);
            else if (effect != "None")
                fade(500);
            line.resize(with);
        }
        if (line.starts_with("with ")) {
            fade(500);
            return;
        }
        if (line.starts_with("scene ")) {
            scene.sprites.clear();
            scene.setBackground(resource(line.substr(6)));
            return;
        }
        if (line.starts_with("show ")) {
            string body = line.substr(5);
            if (body.ends_with(":"))
                body.pop_back();
            auto tokens = split(body);
            size_t i = 0;
            string name, alias, position;
            int z = INT32_MIN;
            while (i < tokens.size() && tokens[i] != "at" && tokens[i] != "as" && tokens[i] != "zorder") {
                if (i) name += ' ';
                name += tokens[i++];
            }
            for (; i + 1 < tokens.size(); i += 2) {
                if (tokens[i] == "as") alias = tokens[i + 1];
                if (tokens[i] == "at") position = tokens[i + 1];
                if (tokens[i] == "zorder") z = int(number(tokens[i + 1]));
            }
            lastLayer = layer(alias.empty() ? name.substr(0, name.find(' ')) : alias);
            auto &s = scene.sprites[lastLayer];
            if (s.file.empty() || !position.empty()) {
                s.centered = true;
                s.y = float(height);
                s.x = width * (position == "left" ? .25f : position == "right" ? .75f : .5f);
            }
            if (z != INT32_MIN) s.z = z;
            s.file = resource(name);
            auto scale = scales.find(resourceName(name));
            s.scale = scale == scales.end() ? 1.f : scale->second;
            return;
        }
        if (line.starts_with("hide ")) {
            scene.remove(layer(line.substr(5)));
            return;
        }
        auto a = split(line);
        static const unordered_set<string> transforms = {"linear", "ease", "easein", "easeout",
            "xpos", "ypos", "xalign", "yalign", "xanchor", "yanchor", "xoffset", "yoffset",
            "alpha", "zoom", "xzoom", "yzoom", "rotate"};
        if (a.size() >= 2 && transforms.count(a[0])) {
            transform(a);
            return;
        }
        if (a.size() >= 2 && (a[0] == "play" || a[0] == "stop" || a[0] == "voice")) {
            auto &bus = a[0] == "voice"   ? scene.voice
                        : a[1] == "music" ? scene.music
                                          : scene.effect;
            bus = a[0] == "stop" ? ""
                                 : resource(a[0] == "voice" ? a[1]
                                            : a.size() > 2  ? a[2]
                                                            : "",
                                            true);
            return;
        }
        if (line.starts_with("$")) {
            story_extra::assignVar(vars, line.substr(1));
            return;
        }
        if (line.starts_with("python") || line.ends_with(":")) {
            return;
        }
        auto quote = line.find_first_of("\"'");
        if (quote != string::npos && line.back() == line[quote] && line.size() > quote + 1) {
            speaker = trim(line.substr(0, quote));
            if (auto it = characters.find(speaker); it != characters.end())
                speaker = it->second;
            say(expand(line.substr(quote + 1, line.size() - quote - 2)));
        } else {
            failed = true;
        }
    }
};
} // namespace
} // namespace ocha::playback
