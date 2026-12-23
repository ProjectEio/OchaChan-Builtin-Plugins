#pragma once
#include "story.hpp"

namespace ocha::playback {
namespace {
struct CompiledStory : Story {
    void indexLine(const string &l, size_t i) override {
        if (l.starts_with("@label "))
            labels[lower(trim(l.substr(7)))] = i + 1;
    }
    bool moreChoices() override {
        if (pc < lines.size() && lines[pc].starts_with("@choice "))
            return true;
        return false;
    }
    void selectTarget(const string &target) override {
        if (auto it = labels.find(lower(trim(target))); it != labels.end())
            pc = it->second;
        else
            failed = true;
    }
    void execute(const string &raw) override {
        if (raw.starts_with("@label "))
            return;
        if (raw == "@stop") {
            ended = true;
            return;
        }
        if (raw.starts_with("@goto ")) {
            string tgt = lower(trim(raw.substr(6)));
            if (auto it = labels.find(tgt); it != labels.end())
                pc = it->second;
            else
                failed = true;
            return;
        }
        if (raw.starts_with("@bg ")) {
            scene.setBackground(resource(raw.substr(4)));
            fade(350);
            return;
        }
        if (raw.starts_with("@ch ")) {
            auto &s = scene.sprites[0];
            s.file = resource(raw.substr(4));
            s.centered = true;
            s.x = width * .5f;
            s.y = float(height);
            return;
        }
        if (raw.starts_with("@bgm ")) {
            scene.music = resource(raw.substr(5), true);
            return;
        }
        if (raw.starts_with("@text ")) {
            say(raw.substr(6));
            return;
        }
        if (raw.starts_with("@choice ")) {
            string body = raw.substr(8);
            auto tab = body.find('\t');
            if (tab == string::npos)
                option(body, "");
            else
                option(body.substr(0, tab), body.substr(tab + 1));
            return;
        }
    }
};
} // namespace
} // namespace ocha::playback
