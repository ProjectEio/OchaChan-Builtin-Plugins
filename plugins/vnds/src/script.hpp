#pragma once
#include "story.hpp"

namespace ocha::playback {
namespace {
struct VNDS : Story {
    void selectTarget(const string &) override { vars["selected"] = to_string(selected); }
    string expand(const string &s) const { return story_extra::expand(vars, s, '{', '}'); }
    void indexLine(const string &l, size_t i) override {
        if (l.starts_with("label "))
            labels[labelName(l.substr(6))] = i + 1;
    }
    void execute(const string &line) override {
        auto a = split(line);
        if (a.empty() || a[0] == "label" || a[0] == "fi" || a[0] == "delay" ||
            a[0] == "cleartext" || line[0] == '#')
            return;
        if (a[0] == "else") {
            skipBlock("if", "else", "fi", false);
            return;
        }
        if (a.size() < 2) {
            failed = true;
            return;
        }
        if (a[0] == "text") {
            string v = trim(line.substr(5));
            if (v == "!" || v == "~")
                return;
            if (v.starts_with("@"))
                v.erase(0, 1);
            say(expand(v));
        } else if (a[0] == "bgload") {
            scene.setBackground(resource(expand(a[1])));
            if (a.size() > 2)
                fade(number(a[2]) * 1000.f / 60);
        } else if (a[0] == "setimg" && a.size() >= 4) {
            int slot = int(scene.sprites.size());
            scene.sprites[slot] = {resource(expand(a[1])), number(expand(a[2])), number(expand(a[3]))};
        } else if (a[0] == "goto") {
            jump(a[1]);
        } else if (a[0] == "jump") {
            transfer(a[1], a.size() > 2 ? a[2] : "");
        } else if (a[0] == "setvar") {
            failed = !story_extra::assignVar(vars, trim(line.substr(6)));
        } else if (a[0] == "choice") {
            for (auto &v : split(line.substr(7), "|"))
                option(expand(trim(v)), "selected");
        } else if (a[0] == "if") {
            if (!evalSimpleCondition(line.substr(2))) skipBlock("if", "else", "fi", true);
        } else if (a[0] == "music") {
            scene.music = resource(a[1], true);
        } else if (a[0] == "sound") {
            scene.effect = resource(a[1], true);
            scene.stopEffect = scene.effect.empty();
        } else {
            failed = true;
        }
    }
};
} // namespace
} // namespace ocha::playback
