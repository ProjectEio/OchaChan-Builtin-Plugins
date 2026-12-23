#pragma once
#include "cst.hpp"
#include "archive_resources.hpp"
#include "package.hpp"
#include "story.hpp"

namespace ocha::playback {
namespace {
struct CatSystem : Story {
    static bool mount(Resources &arc, ocha_session h, const string &selected, string &entry) {
        const auto base = dirOf(selected);
        if (!mountSiblings<readArchiveResources<pack::mountKif>>(arc, h, selected, base, ".int", ".cst")) return false;
        if (lower(selected).ends_with(".cst")) {
            entry = resourceName(selected);
            return arc.find(entry);
        }
        for (const char *cand : {"start.cst", "scene/start.cst"}) {
            if (arc.find(base + cand)) {
                entry = base + cand;
                return true;
            }
        }
        for (const auto &[k, _] : arc.files) {
            if (k.ends_with(".cst")) {
                entry = k;
                return true;
            }
        }
        return false;
    }

    static string cleanCatText(const string &raw) {
        string out;
        out.reserve(raw.size());
        for (size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] == '\\' && i + 1 < raw.size()) {
                char n = raw[++i];
                if (n == 'n' || n == 's') out += ' ';
                else if (n == '\'') out += '\'';
                continue;
            }
            if (raw[i] == '@') continue;
            out += raw[i];
        }
        return trim(out);
    }

    bool loadScript(const string &file) override {
        if (!arc) return false;
        Bytes raw = arc->read(file, 16u << 20);
        if (raw.empty()) return false;
        vector<cst::Entry> entries;
        if (!cst::parse(raw, entries)) return false;
        lines.clear();
        currentFile = resourceName(file);
        string pendingText;
        for (const auto &e : entries) {
            string decoded = decode(Bytes(e.text.begin(), e.text.end()));
            switch (e.type) {
            case 0x21:
                lines.push_back("@speaker " + cleanCatText(decoded));
                break;
            case 0x20: {
                string t = cleanCatText(decoded);
                if (!t.empty()) {
                    if (!pendingText.empty()) pendingText += ' ';
                    pendingText += t;
                }
                break;
            }
            case 0x02:
            case 0x03:
                if (!pendingText.empty()) {
                    lines.push_back("@say " + pendingText);
                    pendingText.clear();
                }
                break;
            case 0x30:
                if (!decoded.empty())
                    lines.push_back("@cmd " + trim(decoded));
                break;
            default:
                break;
            }
        }
        if (!pendingText.empty())
            lines.push_back("@say " + pendingText);
        indexLabels();
        pc = 0;
        return !lines.empty();
    }

    void indexLine(const string &, size_t) override {}

    void execute(const string &line) override {
        if (line.starts_with("@speaker ")) {
            speaker = line.substr(9);
        } else if (line.starts_with("@say ")) {
            say(line.substr(5));
        } else if (line.starts_with("@cmd ")) {
            auto parts = split(line.substr(5));
            if (parts.empty()) return;
            string op = lower(parts[0]);
            if (op == "bg" && parts.size() >= 3) {
                if (parts[2] == "0") scene.setBackground({});
                else scene.setBackground(resource(parts[2]));
            } else if ((op == "fg" || op == "cg" || op == "eg") && parts.size() >= 3) {
                int slot = layer(parts[1]);
                if (parts[2] == "0") scene.sprites.erase(slot);
                else scene.sprites[slot] = {resource(parts[2]), 0, 0};
            } else if (op == "bgm" && parts.size() >= 3) {
                scene.music = resource(parts[2], true);
            } else if (op == "pcm" && parts.size() >= 2) {
                scene.voice = resource(parts[1], true);
            } else if (op == "se" && parts.size() >= 3) {
                if (parts[2] != "end" && parts[2] != "fade")
                    scene.effect = resource(parts[2] == "loop" && parts.size() >= 4 ? parts[3] : parts[2], true);
            } else if (op == "next" && parts.size() >= 2) {
                string next = parts[1];
                if (!lower(next).ends_with(".cst")) next += ".cst";
                string resolved = resolveScript(next);
                if (!resolved.empty()) loadScript(resolved);
                else ended = true;
            }
        }
    }
};
} // namespace
} // namespace ocha::playback
