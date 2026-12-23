#pragma once
#include "story.hpp"

namespace ocha::playback {
namespace {
struct Suika2 : Story {
    string expand(const string &s) const {
        return story_extra::expand(vars, s, '$', 0);
    }
    void indexLine(const string &l, size_t i) override {
        if (l.starts_with(":"))
            labels[labelName(l.substr(1))] = i + 1;
        else if (l.starts_with("*"))
            labels[labelName(l)] = i + 1;
    }
    void execute(const string &raw) override {
        string line = trim(raw);
        if (line.empty() || line.starts_with("#") || line.starts_with(":"))
            return;
        if (line.starts_with("@") || (line.starts_with("[") && line.ends_with("]"))) {
            bool bracket = line.starts_with("[");
            string inner = bracket ? line.substr(1, line.size() - 2) : line.substr(1);
            auto sp = inner.find_first_of(" \t");
            string cmd = lower(inner.substr(0, sp));
            auto kv = sp == string::npos ? map<string, string>{} : attrs(inner.substr(sp + 1));
            auto posArgs = sp == string::npos ? vector<string>{} : split(inner.substr(sp + 1));
            if (cmd == "bg") {
                string f = kv.count("file") ? kv["file"] : (posArgs.empty() ? "" : posArgs[0]);
                scene.setBackground(resource(f));
                if (kv.count("time"))
                    fade(number(kv["time"]) * 1000.f);
                return;
            }
            if (cmd == "ch") {
                string name =
                    kv.count("name") ? kv["name"] : (posArgs.empty() ? "center" : posArgs[0]);
                string f = kv.count("file") ? kv["file"] : (posArgs.size() > 1 ? posArgs[1] : "");
                string align = kv.count("align") ? lower(kv["align"]) : lower(name);
                int slot = layer(name);
                if (lower(f) == "none")
                    scene.sprites.erase(slot);
                else {
                    auto &s = scene.sprites[slot];
                    s.file = resource(f);
                    s.centered = true;
                    s.y = float(height);
                    s.x = width * (align == "left" ? .25f : align == "right" ? .75f : .5f);
                }
                return;
            }
            if (cmd == "bgm") {
                if (kv["stop"] == "true" || (!posArgs.empty() && lower(posArgs[0]) == "stop"))
                    scene.music.clear();
                else
                    scene.music = resource(
                        kv.count("file") ? kv["file"] : (posArgs.empty() ? "" : posArgs[0]), true);
                return;
            }
            if (cmd == "se") {
                scene.effect = resource(
                    kv.count("file") ? kv["file"] : (posArgs.empty() ? "" : posArgs[0]), true);
                return;
            }
            if (cmd == "goto" || cmd == "gosub") {
                if (cmd == "goto" || remember())
                    jump(kv.count("label") ? kv["label"] : (posArgs.empty() ? "" : posArgs[0]));
                return;
            }
            if (cmd == "return") {
                returnFromCall();
                return;
            }
            if (cmd == "load" && !posArgs.empty()) {
                transfer(kv.count("file") ? kv["file"] : posArgs[0],
                         kv.count("label") ? kv["label"] : posArgs.size() > 1 ? posArgs[1] : "");
                return;
            }
            if (cmd == "set" && sp != string::npos) {
                failed = !story_extra::assignVar(vars, inner.substr(sp + 1));
                return;
            }
            if ((cmd == "if" || cmd == "unless") && posArgs.size() >= 4) {
                auto last = inner.find_last_of(" \t");
                bool pass = evalSimpleCondition(inner.substr(sp + 1, last - sp - 1));
                if (pass == (cmd == "if")) jump(posArgs.back());
                return;
            }
            if (cmd == "choose" || cmd == "menu") {
                for (int idx = 1; idx <= 8; ++idx) {
                    string tk = "text" + to_string(idx);
                    string lk = "label" + to_string(idx);
                    if (kv.count(tk))
                        option(kv[tk], kv.count(lk) ? kv[lk] : "");
                }
                if (choices.empty() && posArgs.size() >= 2) {
                    for (size_t j = 0; j + 1 < posArgs.size(); j += 2)
                        option(posArgs[j], posArgs[j + 1]);
                }
                if (choices.empty())
                    failed = true;
                return;
            }
            if (cmd == "shake") {
                shake(400, 12, 8);
                return;
            }
            if (cmd == "wait")
                return;
            failed = true;
            return;
        }
        if (line.starts_with("*")) {
            auto second = line.find('*', 1);
            if (second != string::npos) {
                speaker = trim(line.substr(1, second - 1));
                say(expand(line.substr(second + 1)));
                return;
            }
        }
        say(expand(line));
    }
};
} // namespace
} // namespace ocha::playback
