#pragma once
#include "story.hpp"

namespace ocha::playback {
namespace {
struct TaggedStory : Story {
    using Attributes = map<string, string>;
    struct Link {
        string file, target, expression;
    };
    vector<Link> links;
    map<string, string> characters;
    void indexLine(const string &l, size_t i) override {
        if (l.starts_with("*")) labels[labelName(l)] = i + 1;
    }
    static string innerTag(const string &s) {
        if (s.starts_with("@")) return trim(s.substr(1));
        if (s.starts_with("[") && s.ends_with("]")) return trim(s.substr(1, s.size() - 2));
        return {};
    }
    static string tagName(const string &s) {
        auto body = innerTag(s);
        return lower(body.substr(0, body.find_first_of(" \t")));
    }
    bool moreChoices() override {
        while (pc < lines.size()) {
            const auto &s = lines[pc];
            auto tag = tagName(s);
            if (!s.empty() && !s.starts_with(";") && tag != "endlink" && tag != "r")
                return tag == "link" || tag == "glink";
            ++pc;
        }
        return false;
    }
    void selectTarget(const string &) override {
        if (selected < 1 || size_t(selected) > links.size()) {
            failed = true;
            return;
        }
        auto link = links[selected - 1];
        links.clear();
        if (!link.expression.empty() && !story_extra::assignVar(vars, link.expression)) {
            failed = true;
            return;
        }
        if (!link.file.empty() || !link.target.empty()) transfer(link.file, link.target);
    }
    bool appendLine(const string &raw) override {
        string s = trim(raw);
        if (s.empty() || s.starts_with(";")) return true;
        if (s.starts_with("@") || s.find('[') == string::npos)
            return Story::appendLine(s);
        size_t pos = 0;
        while (pos < s.size()) {
            if (lines.size() >= 100000) return false;
            if (s[pos] != '[') {
                auto next = s.find('[', pos);
                if (auto body = trim(s.substr(pos, next - pos)); !body.empty())
                    lines.push_back(std::move(body));
                pos = next;
                continue;
            }
            char quote = 0;
            size_t end = pos + 1;
            for (; end < s.size(); ++end) {
                char c = s[end];
                if (quote) {
                    if (c == quote) quote = 0;
                } else if (c == '"' || c == '\'') quote = c;
                else if (c == ']') break;
            }
            if (end == s.size()) return false;
            lines.push_back(s.substr(pos, end - pos + 1));
            pos = end + 1;
        }
        return true;
    }
    void branch(bool seekAlternative) {
        int depth = 0;
        while (pc < lines.size()) {
            const auto &s = lines[pc++];
            auto name = tagName(s);
            if (name == "if") ++depth;
            else if (name == "endif") {
                if (!depth) return;
                --depth;
            } else if (!depth && seekAlternative) {
                if (name == "else") return;
                if (name == "elsif" || name == "elseif") {
                    auto kv = attrs(innerTag(s).substr(name.size()));
                    if (evalSimpleCondition(kv["exp"])) return;
                }
            }
        }
        failed = true;
    }
    void appearance(Sprite &sp, const Attributes &kv) {
        auto set = [&](const char *name, float &field, float scale = 1) {
            if (auto it = kv.find(name); it != kv.end())
                field = number(it->second, field * scale) / scale;
        };
        set("left", sp.x);
        set("top", sp.y);
        set("width", sp.width);
        set("height", sp.height);
        set("opacity", sp.alpha, 255);
        set("rotate", sp.rotation);
        set("zoom", sp.scale, 100);
        sp.alpha = clamp(sp.alpha, 0.f, 1.f);
        sp.scale = clamp(sp.scale, .01f, 10.f);
        if (kv.count("left")) sp.anchorX = 0;
        if (kv.count("top")) sp.anchorY = 0;
        if (kv.count("zindex")) sp.z = int(number(kv.at("zindex")));
        if (kv.count("index")) sp.z = int(number(kv.at("index")));
        if (kv.count("visible")) sp.hidden = !story_extra::Expression::truth(kv.at("visible"));
        if (kv.count("reflect")) sp.flip = story_extra::Expression::truth(kv.at("reflect"));
    }
    void movement(int slot, Attributes &kv) {
        if (!scene.sprites.count(slot)) return;
        auto sp = scene.sprites.at(slot);
        appearance(sp, kv);
        int ms = int(number(kv["time"], 300));
        bool linear = !kv.count("accel") || !number(kv["accel"]);
        if (!kv.count("path")) {
            failed = !scene.animate(slot, sp, ms, linear);
            return;
        }
        const auto &path = kv["path"];
        size_t pos = 0;
        while ((pos = path.find('(', pos)) != string::npos) {
            size_t end = path.find(')', pos + 1);
            if (end == string::npos) { failed = true; return; }
            auto xyz = split(path.substr(pos + 1, end - pos - 1), ",");
            if (xyz.size() < 2) { failed = true; return; }
            sp.x = number(xyz[0], sp.x);
            sp.y = number(xyz[1], sp.y);
            if (xyz.size() >= 3)
                sp.alpha = clamp(number(xyz[2], sp.alpha * 255) / 255.f, 0.f, 1.f);
            if (!scene.animate(slot, sp, ms, linear)) { failed = true; return; }
            pos = end + 1;
        }
    }
    void dialogueLine(string line) {
        for (;;) {
            auto tag = tagName(line);
            if (tag == "emb") {
                auto kv = attrs(innerTag(line).substr(3));
                string value;
                if (story_extra::Expression{vars, kv["exp"]}.read(value)) text += value;
            } else if (tag == "r") text += '\n';
            else text += line;
            if (pc >= lines.size() || text.size() > 65536) break;
            const auto &next = lines[pc];
            auto name = tagName(next);
            if (name != "emb" && name != "r" &&
                (next.starts_with("[") || next.starts_with("@") || next.starts_with("*") ||
                 next.starts_with("#") || (tag != "r" && tag != "emb"))) break;
            line = next;
            ++pc;
        }
        string body = std::move(text);
        text.clear();
        say(std::move(body));
    }
    void runTags(const string &raw) {
        string line = trim(raw);
        if (line.empty() || line.starts_with(";") || line.starts_with("*")) return;
        if (line.starts_with("#")) {
            speaker = trim(line.substr(1));
            return;
        }
        auto inner = innerTag(line);
        auto tag = tagName(line);
        if (inner.empty() || tag == "emb") {
            dialogueLine(line);
            return;
        }
        auto kv = attrs(inner.substr(tag.size()));
        if (tag == "link" && !kv.count("text") && pc + 1 < lines.size() &&
            tagName(lines[pc + 1]) == "endlink") {
            kv["text"] = lines[pc];
            pc += 2;
        }
        if (kv.count("cond") && !evalSimpleCondition(kv["cond"])) return;
        for (auto &[key, val] : kv) {
            if (val.starts_with("&") && key != "exp") {
                string result;
                if (story_extra::Expression{vars, string_view(val).substr(1)}.read(result))
                    val = std::move(result);
            }
        }
        if (tag == "if") {
            if (!evalSimpleCondition(kv["exp"])) branch(true);
        } else if (tag == "else" || tag == "elsif" || tag == "elseif") {
            branch(false);
        } else if (tag == "eval") {
            if (kv.count("exp")) story_extra::assignVar(vars, kv["exp"]);
        } else if (tag == "iscript") {
            // Never execute or display embedded TJS/JavaScript as dialogue.
            while (pc < lines.size() && tagName(lines[pc]) != "endscript") ++pc;
            if (pc < lines.size()) ++pc;
            else failed = true;
        } else if (tag == "trans") {
            fade(number(kv["time"], 400));
        } else if (tag == "move" || tag == "chara_move") {
            movement(layer(kv.count("name") ? kv["name"] : kv["layer"]), kv);
        } else if (tag == "bg" || tag == "image") {
            if (tag == "bg" || kv["layer"] == "base")
                scene.background = resource(kv["storage"]);
            else if (!kv["storage"].empty()) {
                int slot = layer(kv["layer"]);
                scene.remove(slot);
                auto &s = scene.sprites[slot];
                s.file = resource(kv["storage"]);
                appearance(s, kv);
            }
            if (kv.count("time")) fade(number(kv["time"]));
        } else if (tag == "layopt" || tag == "pimage") {
            if (tag == "layopt" && kv["layer"].starts_with("message")) return;
            int slot = layer(kv["layer"]);
            if (scene.sprites.count(slot)) appearance(scene.sprites.at(slot), kv);
        } else if (tag == "chara_new" || tag == "chara_face") {
            string key = kv["name"];
            if (tag == "chara_face") key += "/" + kv["face"];
            if (characters.size() < 1024) characters[key] = kv["storage"];
        } else if (tag == "chara_show" || tag == "fg" || tag == "chara_mod") {
            string name = kv.count("name") ? kv["name"] : kv["storage"];
            string key = kv.count("face") ? name + "/" + kv["face"] : name;
            int slot = layer(name);
            auto &s = scene.sprites[slot];
            if (s.file.empty()) {
                s.centered = true;
                s.x = width * .5f;
                s.y = float(height);
            }
            s.file = resource(kv.count("storage") ? kv["storage"] :
                              characters.count(key) ? characters.at(key) : name);
            s.hidden = false;
            appearance(s, kv);
            if (kv.count("time")) fade(number(kv["time"]));
        } else if (tag == "chara_hide" || tag == "freeimage") {
            if (kv["layer"] == "base") scene.background.clear();
            else scene.remove(layer(kv.count("name") ? kv["name"] : kv["layer"]));
            if (kv.count("time")) fade(number(kv["time"]));
        } else if (tag == "playbgm") scene.music = resource(kv["storage"], true);
        else if (tag == "stopbgm") scene.music.clear();
        else if (tag == "playse") scene.effect = resource(kv["storage"], true);
        else if (tag == "stopse") { scene.stopEffect = true; scene.effect.clear(); }
        else if (tag == "quake")
            shake(number(kv["time"], 300), number(kv["hmax"], 10), number(kv["vmax"], 10));
        else if (tag == "jump" || tag == "call") {
            if (tag == "jump" || remember()) transfer(kv["storage"], kv["target"]);
        } else if (tag == "return") returnFromCall();
        else if (tag == "glink" || tag == "link") {
            if (choices.empty()) links.clear();
            links.push_back({kv["storage"], kv["target"], kv["exp"]});
            option(kv.count("text") ? kv["text"] : kv["target"], "#" + to_string(links.size()));
            if (!failed && kv.count("x") && kv.count("y") && kv["x"] != "auto") {
                auto &c = choices.back();
                c.x = number(kv["x"]) * 1280 / width;
                c.y = number(kv["y"]) * 720 / height;
                c.w = clamp(number(kv["width"], 280) * 1280 / width, 32.f, 1280.f);
                c.h = clamp(number(kv["height"], 56) * 720 / height, 24.f, 720.f);
            }
        }
    }
};
} // namespace
} // namespace ocha::playback
