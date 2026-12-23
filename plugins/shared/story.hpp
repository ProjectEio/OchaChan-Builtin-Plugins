#pragma once
#include "formats.hpp"
#include "runtime/reader.hpp"
#include "story_extra.hpp"
#include <unordered_set>

namespace ocha::playback {
namespace {
string trim(string s) {
    auto a = s.find_first_not_of(" \r\n\t");
    if (a == string::npos)
        return {};
    return s.substr(a, s.find_last_not_of(" \r\n\t") - a + 1);
}
string unquote(string s) {
    s = trim(s);
    if (s.size() >= 2 && (s[0] == '"' || s[0] == '\'') && s.back() == s[0])
        return s.substr(1, s.size() - 2);
    return s;
}
[[maybe_unused]] vector<string> split(const string &s, const string &delimiters = " \t") {
    vector<string> result;
    char q = 0;
    size_t start = 0;
    for (size_t i = 0; i <= s.size(); ++i) {
        if (i == s.size() || (!q && delimiters.find(s[i]) != string::npos)) {
            if (i > start)
                result.push_back(unquote(s.substr(start, i - start)));
            start = i + 1;
        } else if (q && s[i] == q)
            q = 0;
        else if (!q && (s[i] == '"' || s[i] == '\''))
            q = s[i];
    }
    return result;
}
[[maybe_unused]] map<string, string> attrs(const string &s) {
    map<string, string> out;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && strchr(" \t\r\n", s[i]))
            ++i;
        size_t ks = i;
        while (i < s.size() && !strchr("= \t\r\n]", s[i]))
            ++i;
        string key = lower(s.substr(ks, i - ks));
        if (key.empty())
            break;
        while (i < s.size() && strchr(" \t", s[i]))
            ++i;
        if (i >= s.size() || s[i] != '=') {
            out[key] = "true";
            continue;
        }
        ++i;
        while (i < s.size() && strchr(" \t", s[i]))
            ++i;
        string val;
        if (i < s.size() && (s[i] == '"' || s[i] == '\'')) {
            char q = s[i++];
            size_t vs = i;
            while (i < s.size() && s[i] != q)
                ++i;
            val = s.substr(vs, i - vs);
            if (i < s.size())
                ++i;
        } else {
            size_t vs = i;
            while (i < s.size() && !strchr(" \t\r\n]", s[i]))
                ++i;
            val = s.substr(vs, i - vs);
        }
        out[key] = std::move(val);
    }
    return out;
}
float number(const string &s, float fallback = 0) {
    char *end = nullptr;
    float n = strtof(s.c_str(), &end);
    return end == s.c_str() || !isfinite(n) ? fallback : clamp(n, -100000.f, 100000.f);
}
string labelName(string s) {
    s = trim(s);
    if (s.starts_with("*") || s.starts_with(":"))
        s.erase(0, 1);
    return lower(s.substr(0, s.find_first_of(" :|\t;")));
}
string fromUtf16(const u8 *p, size_t length, bool bigEndian = false) {
    if (length % 2) return {};
    string out;
    auto unit = [&](size_t i) { return bigEndian ? u32(p[i] * 256 + p[i + 1]) : le16(p + i); };
    for (size_t i = 0; i < length; i += 2) {
        u32 cp = unit(i);
        if (cp == 0) return {};
        if (cp >= 0xd800 && cp < 0xdc00) {
            i += 2;
            if (i >= length) return {};
            u32 low = unit(i);
            if (low < 0xdc00 || low >= 0xe000) return {};
            cp = 0x10000 + ((cp - 0xd800) << 10) + low - 0xdc00;
        } else if (cp >= 0xdc00 && cp < 0xe000) return {};
        if (cp < 128) out += char(cp);
        else {
            if (cp >= 0x10000) {
                out += char(0xf0 | (cp >> 18));
                out += char(0x80 | ((cp >> 12) & 63));
            } else if (cp >= 2048) out += char(0xe0 | (cp >> 12));
            else out += char(0xc0 | (cp >> 6));
            if (cp >= 2048) out += char(0x80 | ((cp >> 6) & 63));
            out += char(0x80 | (cp & 63));
        }
    }
    return out;
}
string decode(const Bytes &b) {
    if (b.size() >= 2 && (le16(b.data()) == 0xfeff || le16(b.data()) == 0xfffe))
        return fromUtf16(b.data() + 2, b.size() - 2, b[0] == 0xfe);
    string raw(b.begin(), b.end());
    if (raw.find('\0') != string::npos)
        return {};
    if (raw.starts_with("\xef\xbb\xbf"))
        raw.erase(0, 3);
    for (size_t i = 0; i < raw.size();) {
        unsigned char c = raw[i++];
        if (c < 128)
            continue;
        int n = c >= 0xc2 && c < 0xe0    ? 1
                : c >= 0xe0 && c < 0xf0  ? 2
                : c >= 0xf0 && c <= 0xf4 ? 3
                                         : -1;
        if (n < 0 || i + n > raw.size())
            return utf8(raw);
        if ((c == 0xe0 && u8(raw[i]) < 0xa0) || (c == 0xed && u8(raw[i]) >= 0xa0) ||
            (c == 0xf0 && u8(raw[i]) < 0x90) || (c == 0xf4 && u8(raw[i]) >= 0x90))
            return utf8(raw);
        while (n--)
            if ((raw[i++] & 0xc0) != 0x80)
                return utf8(raw);
    }
    return raw;
}
bool safeRel(string_view path) {
    return ocha_valid_path_n(path.data(), path.size());
}
string dirOf(const string &path) {
    return path.substr(0, path.rfind('/') + 1);
}
string rootPrefix(const string &entry) {
    const string path = resourceName(entry);
    // Use this plugin's most specific script path even for nested imports.
    size_t n = 0;
    for (const auto &rule : spec.detectors) {
        if (!rule.source || rule.path[0] == '.')
            continue;
        string suffix = resourceName(rule.path);
        if (path == suffix || path.ends_with("/" + suffix))
            n = max(n, suffix.size());
    }
    return n ? path.substr(0, path.size() - n) : dirOf(path);
}

struct StoryState {
    const Resources *arc = nullptr;
    string root, currentFile;
    vector<string> lines, targets;
    vector<pair<string, size_t>> callStack;
    unordered_map<string, size_t> labels;
    map<string, string> images, vars;
    map<string, int> layers;
    vector<Choice> choices;
    Scene scene;
    Bookmark mark;
    string text, speaker, title;
    int width = 1280, height = 720, lastLayer = 0, selected = 0;
    bool ended = false, failed = false, waitingNext = false;
    bool autoAdvance = false;
    size_t pc = 0;
    int budget = 1000000;
};

struct Story : StoryState {
    virtual ~Story() = default;
    virtual void execute(const string &line) = 0;
    virtual void indexLine(const string &line, size_t i) = 0;
    virtual bool moreChoices() { return false; }
    virtual void selectTarget(const string &target) { jump(target); }
    virtual string initialLabel() const { return {}; }
    virtual bool appendLine(const string &line) {
        lines.push_back(trim(line));
        return true;
    }
    void configure(ocha_session, const Resources &, const string &, string &, string &,
                   string &) {}

    int layer(const string &name) {
        if (name.empty())
            return 0;
        if (name.find_first_not_of("0123456789") == string::npos)
            return clamp(int(number(name)), 0, 4095);
        if (auto it = layers.find(name); it != layers.end())
            return it->second;
        if (layers.size() > 64) {
            failed = true;
            return 0;
        }
        return layers.emplace(name, 4096 + int(layers.size())).first->second;
    }

    string resource(string s, bool audio = false) {
        s = resourceName(unquote(s));
        if (s.empty() || s == "~" || s == "none" || s == "black" || s == "null")
            return {};
        if (auto i = images.find(s); i != images.end())
            s = i->second;
        if (audio && (s.ends_with(".ogg") || s.ends_with(".wav") || s.ends_with(".mp3")))
            s.resize(s.size() - 4);
        auto exists = [&](const string &key) {
            if (!arc)
                return false;
            return audio ? (arc->find(key + ".ogg") || arc->find(key + ".wav"))
                         : (arc->find(key) || arc->hasImage(key));
        };
        if (exists(s))
            return s;
        if (!root.empty() && exists(root + s))
            return root + s;
        string underscored = s;
        replace(underscored.begin(), underscored.end(), ' ', '_');
        if (exists(underscored))
            return underscored;
        static constexpr const char *dirs[] = {
            "images/",     "background/", "foreground/",      "bgimage/",      "fgimage/",
            "bg/",         "ch/",         "game/background/", "game/figure/",  "game/bgm/",
            "game/vocal/", "game/se/",    "game/audio/",      "data/bgimage/", "data/fgimage/",
            "data/bgm/",   "data/sound/", "audio/",           "sound/",        "music/",
            "bgm/",        "se/",         "vocal/",
        };
        for (auto dir : dirs) {
            string key = root + dir + s;
            if (exists(key))
                return key;
            string bare = string(dir) + s;
            if (exists(bare))
                return bare;
        }
        return s;
    }

    string resolveScript(string target) const {
        target = resourceName(unquote(target));
        if (!safeRel(target) || !arc)
            return {};
        if (!currentFile.empty() && arc->files.count(dirOf(currentFile) + target))
            return dirOf(currentFile) + target;
        if (arc->find(target))
            return target;
        static constexpr const char *dirs[] = {
            "", "game/scene/", "data/scenario/", "scenario/", "script/", "txt/",
        };
        for (auto d : dirs) {
            string cand = root + d + target;
            if (arc->find(cand))
                return cand;
            if (arc->find(string(d) + target))
                return string(d) + target;
        }
        return {};
    }

    void indexLabels() {
        labels.clear();
        images.clear();
        for (size_t i = 0; i < lines.size(); ++i) {
            const string &raw = lines[i];
            string l = trim(raw);
            if (l.empty())
                continue;
            indexLine(l, i);
        }
    }

    virtual bool loadScript(const string &file) {
        if (!arc)
            return false;
        Bytes raw = arc->read(file, 8u << 20);
        if (raw.empty())
            return false;
        string content = decode(raw);
        if (content.empty())
            return false;
        lines.clear();
        currentFile = resourceName(file);
        return compile(content);
    }

    virtual bool compile(const string &content) {
        size_t pos = 0;
        while (pos <= content.size()) {
            size_t end = content.find('\n', pos);
            string line =
                end == string::npos ? content.substr(pos) : content.substr(pos, end - pos);
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (lines.size() >= 100000 || line.size() > 65536)
                return false;
            if ((!line.empty() || end != string::npos) && !appendLine(line))
                return false;
            if (end == string::npos)
                break;
            pos = end + 1;
        }
        indexLabels();
        pc = 0;
        auto first = initialLabel();
        if (!first.empty()) {
            if (auto it = labels.find(first); it != labels.end())
                pc = it->second;
        }
        return !lines.empty();
    }

    bool remember() {
        if (callStack.size() >= 32) {
            failed = true;
            return false;
        }
        callStack.emplace_back(currentFile, pc);
        return true;
    }
    void returnFromCall() {
        if (callStack.empty()) {
            ended = true;
            return;
        }
        auto [file, address] = callStack.back();
        callStack.pop_back();
        if ((currentFile != file && !loadScript(file)) || address > lines.size()) {
            failed = true;
            return;
        }
        pc = address;
    }
    void transfer(const string &file, const string &target) {
        if (!file.empty()) {
            auto path = resolveScript(file);
            if (path.empty() || (currentFile != path && !loadScript(path))) {
                failed = true;
                return;
            }
            pc = 0;
        }
        if (!target.empty() || file.empty()) jump(target);
    }
    void jump(const string &s) {
        string target = trim(s);
        if (target.empty()) {
            failed = true;
            return;
        }
        if (target.ends_with(".txt") || target.ends_with(".ks") || target.ends_with(".scr") ||
            target.ends_with(".nani")) {
            string resolved = resolveScript(target);
            if (resolved.empty() || !loadScript(resolved))
                failed = true;
            return;
        }
        auto it = labels.find(labelName(target));
        if (it == labels.end())
            failed = true;
        else
            pc = it->second;
    }

    void option(string label, string target) {
        label = trim(label);
        if (label.empty() || choices.size() >= 12) {
            failed = true;
            return;
        }
        choices.push_back({label, int(choices.size() + 1)});
        targets.push_back(trim(target));
    }

    void say(string s) {
        s = trim(s);
        if (s.empty())
            return;
        text = speaker.empty() ? s : speaker + "「" + s + "」";
        speaker.clear();
    }

    void fade(float ms) { scene.fadeMs = int(clamp(ms, 0.f, 10000.f)); }
    void move(float ms) { scene.motionMs = int(clamp(ms, 0.f, 10000.f)); }
    void shake(float ms, float x, float y) {
        scene.shakeMs = int(clamp(ms, 0.f, 10000.f));
        scene.shakeX = clamp(x, -200.f, 200.f);
        scene.shakeY = clamp(y, -200.f, 200.f);
    }

    bool evalSimpleCondition(const string &expr) const {
        return story_extra::evalCondition(vars, expr);
    }
    // Skip nested branches without treating a nested else as our own.
    void skipBlock(string_view start, string_view middle, string_view end, bool allowElse) {
        unsigned depth = 0;
        while (pc < lines.size()) {
            string name = lower(trim(lines[pc++]));
            name = name.substr(0, name.find_first_of(" \t"));
            if (name == start) ++depth;
            else if (name == end) {
                if (!depth) return;
                --depth;
            } else if (!depth && allowElse && name == middle) return;
        }
        failed = true;
    }

    bool start(const Resources &files, const string &entry) {
        static_cast<StoryState &>(*this) = {};
        arc = &files;
        root = rootPrefix(entry);
        return loadScript(entry) && advance();
    }

    bool advance() {
        text.clear();
        choices.clear();
        targets.clear();
        scene.fadeMs = scene.motionMs = scene.shakeMs = 0;
        scene.entrances.clear();
        scene.tracks.clear();
        scene.linear = false;
        scene.stopEffect = false;
        scene.voice.clear();
        scene.effect.clear();
        int commands = 0;
        while (!ended && !failed && budget > 0) {
            if (++commands > 20000) {
                failed = true;
                break;
            }
            if (pc >= lines.size()) {
                returnFromCall();
                continue;
            }
            --budget;
            string line = lines[pc++];
            execute(line);
            if (scene.sprites.size() > 64 || vars.size() > 1024 || text.size() > 65536)
                return false;
            if (!choices.empty() && moreChoices())
                continue;
            if (!failed && (!choices.empty() || !text.empty())) {
                ++mark.page;
                return true;
            }
        }
        return false;
    }

    bool step(int choice = -1) {
        if (ended || failed)
            return false;
        if (!choices.empty()) {
            if (choice < 0 || size_t(choice) >= choices.size())
                return false;
            selected = choices[choice].result;
            if (mark.count >= mark.answers.size())
                return false;
            mark.answers[mark.count++] = u8(selected);
            string target = targets[choice];
            choices.clear();
            targets.clear();
            if (!target.empty()) {
                selectTarget(target);
                if (failed)
                    return false;
            }
        }
        return advance();
    }

    bool restore(const Resources &files, const string &entry, const Bookmark &target) {
        if (!target.page || target.page > 100000 || target.count > target.answers.size())
            return false;
        if (!start(files, entry))
            return false;
        u32 idx = 0;
        while (mark.page < target.page) {
            int pick = -1;
            if (!choices.empty()) {
                if (idx >= target.count)
                    return false;
                pick = int(target.answers[idx++]) - 1;
            }
            if (!step(pick))
                return false;
        }
        return mark.page == target.page && idx == target.count;
    }
};
} // namespace
} // namespace ocha::playback
