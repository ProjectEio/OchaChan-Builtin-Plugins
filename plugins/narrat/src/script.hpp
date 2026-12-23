#pragma once
#include "story.hpp"

namespace ocha::playback {
namespace {
struct Narrat : Story {
    void indexLine(const string &l, size_t i) override {
        if (!lines[i].empty() && lines[i][0] != ' ' && lines[i][0] != '\t' && l.ends_with(":") &&
            !l.starts_with("choice:") && !l.starts_with("//"))
            labels[labelName(l.substr(0, l.size() - 1))] = i + 1;
    }
    string initialLabel() const override { return "main"; }
    bool appendLine(const string &line) override {
        lines.push_back(line);
        return true;
    }
    bool moreChoices() override {
        if (pc < lines.size() && trim(lines[pc]).starts_with("\"") &&
            trim(lines[pc]).find("\":") != string::npos)
            return true;
        return false;
    }
    void execute(const string &raw) override {
        string line = trim(raw);
        if (line.empty() || line.starts_with("//"))
            return;
        if (line.starts_with("\"") && line.find("\":") != string::npos) {
            auto endQ = line.find("\":");
            string lbl = line.substr(1, endQ - 1);
            string tgt;
            if (pc < lines.size()) {
                string nxt = trim(lines[pc]);
                if (lower(nxt).starts_with("jump ")) {
                    tgt = trim(nxt.substr(5));
                    ++pc;
                }
            }
            option(lbl, tgt);
            return;
        }
        if (line.ends_with(":"))
            return;
        auto a = split(line);
        if (a.empty())
            return;
        string cmd = lower(a[0]);
        if (cmd == "set_screen" && a.size() >= 2) {
            scene.setBackground(resource(a[1]));
            fade(350);
            return;
        }
        if (cmd == "talk" && a.size() >= 4) {
            speaker = a[1];
            say(a[3]);
            return;
        }
        if (cmd == "jump" && a.size() >= 2) {
            jump(a[1]);
            return;
        }
        if (cmd == "play" && a.size() >= 3) {
            if (lower(a[1]) == "music")
                scene.music = resource(a[2], true);
            else
                scene.effect = resource(a[2], true);
            return;
        }
        if (cmd == "set" && a.size() >= 3) {
            story_extra::assignVar(vars, a[1] + "=" + a[2]);
            return;
        }
        if (cmd == "choice:")
            return;
        if (line.starts_with("\"") && line.ends_with("\"")) {
            say(unquote(line));
            return;
        }
        say(line);
    }
};
} // namespace
} // namespace ocha::playback
