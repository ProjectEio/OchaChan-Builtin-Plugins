#pragma once
#include "story.hpp"

namespace ocha::playback {
namespace {
struct Naninovel : Story {
    string expand(const string &s) const { return story_extra::expand(vars, s, '{', '}'); }
    void selectTarget(const string &target) override {
        auto dot = target.find('.');
        if (dot == string::npos) {
            if (labels.count(labelName(target))) jump(target);
            else transfer(target + ".nani", {});
        } else {
            transfer(dot ? target.substr(0, dot) + ".nani" : "", target.substr(dot + 1));
        }
    }
    void indexLine(const string &l, size_t i) override {
        if (l.starts_with("#") && l.size() > 1)
            labels[labelName(l.substr(1))] = i + 1;
    }
    bool moreChoices() override {
        while (pc < lines.size() && (lines[pc].empty() || lines[pc].starts_with(";"))) ++pc;
        if (pc < lines.size() && lower(trim(lines[pc])).starts_with("@choice "))
            return true;
        return false;
    }
    void execute(const string &raw) override {
        string line = trim(raw);
        if (line.empty() || line.starts_with(";") || line.starts_with("#"))
            return;
        if (line.starts_with("@")) {
            auto sp = line.find_first_of(" \t");
            string cmd = lower(line.substr(1, sp == string::npos ? sp : sp - 1));
            string rest = sp == string::npos ? "" : trim(line.substr(sp + 1));
            if (cmd == "if") {
                if (!evalSimpleCondition(rest)) skipBlock("@if", "@else", "@endif", true);
                return;
            }
            if (cmd == "else") {
                skipBlock("@if", "@else", "@endif", false);
                return;
            }
            if (cmd == "endif") return;
            if (cmd == "set") {
                failed = !story_extra::assignVar(vars, rest);
                return;
            }
            rest = expand(rest);
            auto a = split(rest);
            map<string, string> params;
            for (const auto &token : a) {
                auto sep = token.find(':');
                if (sep != string::npos)
                    params[lower(token.substr(0, sep))] = unquote(token.substr(sep + 1));
            }
            if (params.count("if") && !evalSimpleCondition(params["if"])) return;
            if (params.count("unless") && evalSimpleCondition(params["unless"])) return;
            if (cmd == "stop") {
                ended = true;
                return;
            }
            if (cmd == "back") {
                scene.background = resource(a.empty() ? "" : a[0]);
                fade(number(params["time"], .4f) * 1000);
                return;
            }
            if (cmd == "char") {
                if (!a.empty()) {
                    int slot = layer(a[0].substr(0, a[0].find('.')));
                    auto &current = scene.sprites[slot];
                    if (current.file.empty()) {
                        current.centered = true;
                        current.x = width * .5f;
                        current.y = float(height);
                    }
                    if (current.file.empty() || a[0].find('.') != string::npos)
                        current.file = resource(a[0]);
                    auto s = current;
                    auto pos = split(params["pos"], ",");
                    if (!pos.empty()) s.x = width * number(pos[0]) / 100;
                    if (pos.size() > 1) s.y = height * (1 - number(pos[1]) / 100);
                    if (pos.size() > 2) s.z = -int(number(pos[2]));
                    s.scale = clamp(number(params["scale"], s.scale), .01f, 10.f);
                    s.alpha = clamp(number(params["opacity"], s.alpha), 0.f, 1.f);
                    if (params.count("look")) s.flip = lower(params["look"]) == "left";
                    if (params.count("visible")) s.hidden = !story_extra::Expression::truth(params["visible"]);
                    if (params.count("time"))
                        failed = !scene.animate(slot, s, int(number(params["time"]) * 1000), true);
                    else current = s;
                }
                return;
            }
            if (cmd == "hide") {
                if (!a.empty())
                    scene.remove(layer(a[0].substr(0, a[0].find('.'))));
                return;
            }
            if (cmd == "bgm" || cmd == "stopbgm") {
                scene.music = resource(a.empty() || cmd == "stopbgm" ? "" : a[0], true);
                return;
            }
            if (cmd == "sfx" || cmd == "stopsfx") {
                scene.stopEffect = cmd == "stopsfx";
                scene.effect = resource(a.empty() || scene.stopEffect ? "" : a[0], true);
                return;
            }
            if ((cmd == "goto" || cmd == "gosub") && !a.empty()) {
                if (cmd == "goto" || remember()) selectTarget(a[0]);
                return;
            }
            if (cmd == "return") {
                returnFromCall();
                return;
            }
            if (cmd == "choice") {
                string label;
                for (auto &token : a) {
                    if (token.find(':') != string::npos && !label.empty()) break;
                    if (!label.empty()) label += ' ';
                    label += token;
                }
                option(label, params["goto"]);
                return;
            }
            return;
        }
        if (auto col = line.find(':'); col != string::npos && col > 0 && col < 40) {
            speaker = trim(line.substr(0, col));
            say(expand(line.substr(col + 1)));
        } else {
            say(expand(line));
        }
    }
};
} // namespace
} // namespace ocha::playback
