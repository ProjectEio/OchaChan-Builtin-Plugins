#pragma once
#include "runtime/scene_state.hpp"

namespace nekopack {
using namespace ocha::playback;

// V3 loose scripts as classified by RxNekoPack/lib/NekoPackTools/Text.cpp.
// ':' binds a speaker to the next text record. The control prefixes belong
// to the script or the title's macros and must never be rendered as prose.
struct Script : Resources {
    struct Line {
        string speaker, body;
    };
    vector<Line> lines;

    bool parse(const Bytes &bytes) {
        if (bytes.empty() || bytes.size() > 4u << 20)
            return false;
        string_view source(reinterpret_cast<const char *>(bytes.data()), bytes.size());
        if (source.starts_with("\xef\xbb\xbf"))
            return false;
        string speaker;
        bool tagged = false;
        while (!source.empty()) {
            size_t end = source.find('\n');
            auto raw = source.substr(0, end);
            source.remove_prefix(end == string_view::npos ? source.size() : end + 1);
            if (raw.ends_with('\r'))
                raw.remove_suffix(1);
            if (raw.empty())
                continue;
            if (raw.size() > 4096 || lines.size() >= 65536 ||
                any_of(raw.begin(), raw.end(),
                       [](unsigned char ch) { return ch < 32 || ch == 127; }))
                return false;
            auto value = utf8(raw);
            if (value.empty() || value.find("\xef\xbf\xbd") != string::npos)
                return false;
            auto first = value.find_first_not_of(" ");
            if (first == string::npos)
                continue;
            switch (value[first]) {
            case '#':
            case '.':
            case ';':
                return false;
            case ':':
                // No voice id, expression or control suffix is accepted here.
                if (first || !speaker.empty() || value.size() < 3 || value.size() > 130 ||
                    value.find(':', 1) != value.size() - 1)
                    return false;
                speaker = value.substr(1, value.size() - 2);
                if (speaker.find_first_not_of(" ") == string::npos)
                    return false;
                tagged = true;
                break;
            default:
                lines.push_back({std::move(speaker), std::move(value)});
                speaker.clear();
                break;
            }
        }
        if (!speaker.empty() || !tagged || lines.empty())
            return false;
        fingerprint = ocha::runtime::fnv1a(bytes.data(), u32(bytes.size()));
        return true;
    }
};
struct Player {
    static constexpr int width = 1280, height = 720;
    const Script *source = nullptr;
    Scene scene;
    Bookmark mark;
    vector<Choice> choices;
    string text;
    bool ended = false;
    bool step(int answer = -1) {
        if (!source || ended || answer != -1)
            return false;
        if (mark.page == source->lines.size()) {
            ended = true;
            return false;
        }
        const auto &line = source->lines[mark.page++];
        if (line.speaker.empty())
            text = line.body;
        else if (line.body.starts_with("「"))
            text = line.speaker + line.body;
        else
            text = "【" + line.speaker + "】\n" + line.body;
        return true;
    }
    bool restore(const Script &s, const string &, const Bookmark &save) {
        if (!save.page || save.page > s.lines.size() || save.count)
            return false;
        source = &s;
        mark.page = save.page - 1;
        return step();
    }
};
} // namespace nekopack
