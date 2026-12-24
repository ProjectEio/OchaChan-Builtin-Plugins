#pragma once
#include "story.hpp"
#include "json_mini.hpp"

namespace ocha::playback {
namespace {
string stripWebgalComment(const string &line) {
    bool inQ = false;
    char q = 0;
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (!inQ && c == ';')
            return line.substr(0, i);
        if (inQ && c == q)
            inQ = false;
        else if (!inQ && (c == '"' || c == '\'')) {
            inQ = true;
            q = c;
        }
    }
    return line;
}
string webgalConfig(const Resources &arc, const string &cfgPath, const string &key) {
    string cfg = decode(arc.read(cfgPath, 1u << 20));
    string lk = lower(key) + ":";
    for (size_t p = 0; p < cfg.size();) {
        size_t end = cfg.find_first_of("\r\n", p);
        string line = trim(cfg.substr(p, end - p));
        if (lower(line).starts_with(lk)) {
            string val = line.substr(lk.size());
            auto semi = val.find(';');
            if (semi != string::npos)
                val.resize(semi);
            return trim(val);
        }
        if (end == string::npos)
            break;
        p = end + 1;
    }
    return {};
}

struct WebGAL : Story {
    void indexLine(const string &l, size_t i) override {
        string clean = trim(stripWebgalComment(l));
        if (clean.starts_with("label:"))
            labels[labelName(clean.substr(6))] = i + 1;
    }
    bool appendLine(const string &s) override {
        string trimmed = trim(s);
        if (!trimmed.empty() && (s[0] == ' ' || s[0] == '\t') &&
            (trimmed[0] == '-' || trimmed[0] == '|') && !lines.empty()) {
            lines.back() += " " + trimmed;
            return true;
        }
        lines.push_back(trimmed);
        return true;
    }
    void configure(ocha_session h, const Resources &arc, const string &entry, string &title,
                   string &cover, string &theme) {
        string cfgPath = rootPrefix(entry) + "config.txt";
        if (!arc.find(cfgPath)) cfgPath = rootPrefix(entry) + "game/config.txt";
        if (arc.find(cfgPath)) {
            if (auto name = webgalConfig(arc, cfgPath, "Game_name"); !name.empty()) {
                title = name;
                ocha_set(h, OCHA_FIELD_TITLE, title.c_str());
            }
            auto rawCover = resourceName(webgalConfig(arc, cfgPath, "Title_img"));
            cover.clear();
            auto isImage = [](const string &p) {
                return p.ends_with(".png") || p.ends_with(".jpg") || p.ends_with(".jpeg") ||
                       p.ends_with(".webp");
            };
            if (!rawCover.empty() && isImage(rawCover) && ocha_valid_path(rawCover.c_str())) {
                const string root = rootPrefix(entry);
                for (const string &cand :
                     {root + rawCover, root + "game/background/" + rawCover, rawCover}) {
                    if (ocha_valid_path(cand.c_str()) && arc.files.contains(cand)) {
                        cover = cand;
                        ocha_set(h, OCHA_FIELD_COVER, cover.c_str());
                        break;
                    }
                }
            }
            theme = resourceName(webgalConfig(arc, cfgPath, "Title_bgm"));
            if (!theme.empty() && !arc.find(theme)) {
                string cand = rootPrefix(entry) + "game/bgm/" + theme;
                if (arc.find(cand))
                    theme = cand;
            }
            if (theme.ends_with(".ogg") || theme.ends_with(".wav"))
                theme.resize(theme.size() - 4);
        }
    }
    void execute(const string &raw) override {
        string line = trim(stripWebgalComment(raw));
        if (line.empty())
            return;
        auto colon = line.find(':');
        if (colon == string::npos) {
            if (line == "end") {
                ended = true;
                return;
            }
            line.insert(0, ":");
            colon = 0;
        }
        string head = trim(line.substr(0, colon));
        string body = trim(line.substr(colon + 1));
        string cmd = lower(head);
        string whenExpr, figId, voiceFile, posMode = "center", target;
        float duration = 400;
        string mainVal = body;
        // Parse trailing -flag / -key=val arguments on WebGAL commands.
        size_t flagPos = string::npos;
        for (size_t i = 0; i < body.size(); ++i) {
            if (body[i] == '-' && i > 0 && i + 1 < body.size() && isalpha(u8(body[i + 1])) &&
                (body[i - 1] == ' ' || body[i - 1] == '\t')) {
                flagPos = i;
                break;
            }
        }
        if (flagPos != string::npos) {
            mainVal = trim(body.substr(0, flagPos));
            string tail = body.substr(flagPos);
            for (const auto &tok : split(tail, " \t")) {
                if (!tok.starts_with("-"))
                    continue;
                string f = tok.substr(1);
                string fl = lower(f);
                if (fl == "left" || fl == "right" || fl == "center")
                    posMode = fl;
                else if (fl.starts_with("id="))
                    figId = f.substr(3);
                else if (fl.starts_with("target="))
                    target = f.substr(7);
                else if (fl.starts_with("duration="))
                    duration = number(f.substr(9), 400);
                else if (fl == "ease=linear")
                    scene.linear = true;
                else if (fl.starts_with("when="))
                    whenExpr = unquote(f.substr(5));
                else if (fl.ends_with(".ogg") || fl.ends_with(".wav") || fl.ends_with(".mp3"))
                    voiceFile = f;
            }
        }
        if (!whenExpr.empty() && !evalSimpleCondition(whenExpr))
            return;
        if (cmd != "setvar" && cmd != "settransform")
            mainVal = story_extra::expand(vars, mainVal, '{', '}');
        if (cmd == "label")
            return;
        if (cmd == "end") {
            ended = true;
            return;
        }
        if (cmd == "changebg") {
            if (lower(mainVal) == "none")
                scene.background.clear();
            else
                scene.setBackground(resource(mainVal));
            fade(duration);
            return;
        }
        if (cmd == "changefigure") {
            int slot = layer(figId.empty() ? "fig_" + posMode : figId);
            if (lower(mainVal) == "none") {
                scene.sprites.erase(slot);
            } else {
                auto &s = scene.sprites[slot];
                s.file = resource(mainVal);
                s.centered = true;
                s.y = float(height);
                s.x = width * (posMode == "left" ? .25f : posMode == "right" ? .75f : .5f);
            }
            return;
        }
        if (cmd == "setanimation") {
            if (target.empty()) target = "fig_center";
            if (target.starts_with("fig-")) target[3] = '_';
            auto it = layers.find(target);
            if (it == layers.end() || !scene.sprites.count(it->second)) return;
            auto initial = scene.sprites.at(it->second);
            string effect = lower(mainVal);
            if (effect == "enter-from-left") initial.offsetX = -float(width);
            else if (effect == "enter-from-right") initial.offsetX = float(width);
            else if (effect == "enter-from-top") initial.offsetY = -float(height);
            else if (effect == "enter-from-bottom") initial.offsetY = float(height);
            else if (effect == "fade-in") initial.alpha = 0;
            else return;
            scene.entrances[it->second] = initial;
            move(duration);
            return;
        }
        if (cmd == "settransform") {
            if (target.empty())
                target = "fig_center";
            if (target.starts_with("fig-"))
                target[3] = '_';
            const auto it = layers.find(target);
            if (it == layers.end()) return;
            auto sprite = scene.sprites.find(it->second);
            if (sprite == scene.sprites.end()) return;
            using Json = json_mini::Value;
            Json transform;
            if (!json_mini::parse(mainVal, transform) || transform.type != Json::Object) return;
            auto set = [](const Json *obj, const char *key, float &field, double min, double max) {
                const auto *value = obj ? obj->get(key) : nullptr;
                if (value && value->type == Json::Number)
                    field = float(clamp(value->n, min, max));
            };
            auto &sp = sprite->second;
            const auto *position = transform.get("position"), *scale = transform.get("scale");
            set(position, "x", sp.offsetX, -100000, 100000);
            set(position, "y", sp.offsetY, -100000, 100000);
            set(scale, "x", sp.scaleX, 0, 10);
            set(scale, "y", sp.scaleY, 0, 10);
            set(&transform, "alpha", sp.alpha, 0, 1);
            set(&transform, "brightness", sp.brightness, 0, 5);
            set(&transform, "contrast", sp.contrast, 0, 5);
            set(&transform, "saturation", sp.saturation, 0, 5);
            move(duration);
            return;
        }
        if (cmd == "miniavatar") {
            scene.face = lower(mainVal) == "none" ? "" : resource(mainVal);
            return;
        }
        if (cmd == "bgm") {
            scene.music = lower(mainVal) == "none" ? "" : resource(mainVal, true);
            return;
        }
        if (cmd == "playeffect" || cmd == "se") {
            scene.effect = resource(mainVal, true);
            return;
        }
        if (cmd == "vocal") {
            scene.voice = resource(mainVal, true);
            return;
        }
        if (cmd == "changescene") {
            jump(mainVal);
            return;
        }
        if (cmd == "callscene") {
            if (remember()) jump(mainVal);
            return;
        }
        if (cmd == "return") {
            returnFromCall();
            return;
        }
        if (cmd == "jumplabel") {
            jump(mainVal);
            return;
        }
        if (cmd == "choose") {
            for (const auto &entry : split(mainVal, "|")) {
                auto sep = entry.find(':');
                if (sep == string::npos)
                    option(entry, "");
                else
                    option(entry.substr(0, sep), entry.substr(sep + 1));
            }
            if (choices.empty())
                failed = true;
            return;
        }
        if (cmd == "setvar") {
            if (mainVal.find('=') == string::npos) {
                failed = true;
                return;
            }
            story_extra::assignVar(vars, mainVal);
            return;
        }
        if (cmd == "intro") {
            string joined = mainVal;
            replace(joined.begin(), joined.end(), '|', '\n');
            say(joined);
            return;
        }
        if (cmd == "say" || head.empty()) {
            if (!voiceFile.empty())
                scene.voice = resource(voiceFile, true);
            say(mainVal);
            return;
        }
        if (cmd == "settextbox" || cmd == "unlockcg" ||
            cmd == "unlockbgm" || cmd == "pixiperform")
            return;
        // Speaker:dialogue line (standard WebGAL dialogue syntax).
        if (!voiceFile.empty())
            scene.voice = resource(voiceFile, true);
        speaker = head;
        say(mainVal);
    }
};
} // namespace
} // namespace ocha::playback
