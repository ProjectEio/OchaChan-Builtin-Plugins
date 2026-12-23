#pragma once
#include "story.hpp"

namespace ocha::playback {
namespace {
struct LightVN : Story {
    bool dialogue = false;

    static void mountLoose(Resources &files, string &entry) {
        if (!entry.ends_with(".xml")) return;
        const auto root = rootPrefix(entry);
        const auto config = decode(files.read(entry, 1u << 20));
        entry.clear();
        // Accept an explicit relative script in either an element or an attribute.
        const auto xml = lower(config);
        for (string key : {"startscript", "start_script", "scriptstart"}) {
            size_t from = xml.find(key);
            if (from == string::npos) continue;
            auto start = xml.find_first_not_of(" \t\r\n>=\"'", from + key.size());
            if (start == string::npos) return;
            auto file = resourceName(xml.substr(start, xml.find_first_of("\"'<>\r\n", start) - start));
            if (!file.ends_with(".txt") || !safeRel(file)) return;
            for (string base : {root, root + "data/", root + "data/scripts/"}) {
                if (files.files.count(base + file)) { entry = base + file; break; }
            }
            return;
        }
        for (const char *candidate : {"data/scripts/start0.txt", "data/scripts/start.txt",
                                      "scripts/start0.txt", "scripts/start.txt"}) {
            if (files.files.count(root + candidate)) { entry = root + candidate; break; }
        }
    }

    bool compile(const string &content) override {
        dialogue = false;
        return Story::compile(content);
    }
    bool appendLine(const string &raw) override {
        auto line = trim(raw);
        if (line.empty() || line.starts_with("//")) return true;
        if (line.starts_with("~")) {
            dialogue = false;
            line = trim(line.substr(1));
        }
        if (line.starts_with("\"") || line.starts_with("-\"")) {
            dialogue = true;
            line.erase(0, line[0] == '-' ? 2 : 1);
        }
        if (dialogue) {
            if (line.ends_with('"')) line.pop_back();
            lines.push_back("\"" + line);
        } else {
            if (auto pos = line.find("//"); pos != line.npos) line.resize(pos);
            for (auto &cmd : split(line, "|")) {
                auto part = trim(cmd);
                if (part.starts_with('.')) part.erase(0, 1);
                if (!part.empty()) lines.push_back(part);
            }
        }
        return lines.size() <= 100000;
    }
    void indexLine(const string &line, size_t i) override {
        if (lower(line).starts_with("bookmark "))
            labels[labelName(line.substr(9))] = i + 1;
    }
    void transfer(string target) {
        auto args = split(trim(target));
        if (args.empty()) { failed = true; return; }
        if (args[0] != "current") jump(args[0]);
        if (!failed && args.size() > 1) jump(args[1]);
    }
    void selectTarget(const string &target) override { transfer(target); }
    void message(const string &text) {
        string body = lower(text);
        size_t pos = 0;
        while ((pos = body.find("<click ", pos)) != body.npos) {
            auto open = body.find('>', pos + 7), close = body.find("</>", pos + 7);
            if (open == body.npos || close == body.npos || close <= open) { failed = true; return; }
            auto action = trim(body.substr(pos + 7, open - pos - 7));
            if (action.starts_with("jump ") || action.starts_with("jumpto "))
                option(text.substr(open + 1, close - open - 1), action.substr(action.find(' ') + 1));
            pos = close + 3;
        }
        if (choices.empty()) say(text);
    }
    void execute(const string &raw) override {
        if (raw.starts_with('"')) { message(raw.substr(1)); return; }
        auto args = split(raw);
        if (args.empty()) return;
        const auto cmd = lower(args[0]);
        if (cmd == "jump" && args.size() >= 2) {
            transfer(raw.substr(4));
        } else if (cmd == "script" && args.size() >= 2) {
            if (lower(args[1]).starts_with("/plugins/lvui/")) return;
            if (callStack.size() >= 32) { failed = true; return; }
            callStack.emplace_back(currentFile, pc);
            transfer(raw.substr(6));
        } else if (cmd == "script_fin") {
            pc = lines.size();
        } else if ((cmd == "bg" || cmd == "bg0") && args.size() >= 3) {
            scene.setBackground(resource(args[2]));
        } else if ((cmd == "cg" || cmd == "cg0" || cmd == "image") && args.size() >= 3) {
            auto &sprite = scene.sprites[layer(args[1])];
            sprite.file = resource(args[2]);
            sprite.x = args.size() >= 4 ? number(args[3]) : 0;
            sprite.y = args.size() >= 5 ? number(args[4]) : 0;
        } else if (cmd == "fadein" && args.size() >= 3) {
            fade(number(args[2]));
        } else if (cmd == "bgm" && args.size() >= 2) {
            auto name = args[1].find('.') == string::npos && args.size() >= 3 ? args[2] : args[1];
            scene.music = resource(name, true);
        } else if (cmd == "sound" && args.size() >= 2) {
            scene.effect = resource(args[1], true);
        }
    }
};
} // namespace
} // namespace ocha::playback
