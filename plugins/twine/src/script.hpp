#pragma once
#include "json_mini.hpp"
#include "compiled_story.hpp"

namespace ocha::playback {
namespace {
namespace story_extra {
inline string htmlDecode(string_view src) {
    string out;
    out.reserve(src.size());
    for (size_t i = 0; i < src.size(); ++i) {
        if (src[i] != '&') {
            out += src[i];
            continue;
        }
        auto semi = src.find(';', i + 1);
        if (semi == string_view::npos || semi - i > 12) {
            out += src[i];
            continue;
        }
        string_view ent = src.substr(i + 1, semi - i - 1);
        if (ent == "amp")
            out += '&';
        else if (ent == "lt")
            out += '<';
        else if (ent == "gt")
            out += '>';
        else if (ent == "quot")
            out += '"';
        else if (ent == "apos" || ent == "#39")
            out += '\'';
        else if (ent == "nbsp")
            out += ' ';
        else if (ent.starts_with("#x") || ent.starts_with("#X")) {
            char *e = nullptr;
            string tmp(ent.substr(2));
            unsigned long cp = strtoul(tmp.c_str(), &e, 16);
            if (e && !*e && cp > 0 && cp <= 0x10ffff)
                json_mini::Parser::appendUtf8(out, uint32_t(cp));
            else
                out.append(src.substr(i, semi - i + 1));
        } else if (ent.starts_with("#")) {
            char *e = nullptr;
            string tmp(ent.substr(1));
            unsigned long cp = strtoul(tmp.c_str(), &e, 10);
            if (e && !*e && cp > 0 && cp <= 0x10ffff)
                json_mini::Parser::appendUtf8(out, uint32_t(cp));
            else
                out.append(src.substr(i, semi - i + 1));
        } else {
            out.append(src.substr(i, semi - i + 1));
        }
        i = semi;
    }
    return out;
}

inline string xmlAttr(string_view tag, string_view name) {
    string needle = string(name) + "=";
    size_t pos = tag.find(needle);
    if (pos == string_view::npos)
        return {};
    pos += needle.size();
    if (pos >= tag.size())
        return {};
    char q = tag[pos];
    if (q == '"' || q == '\'') {
        ++pos;
        auto end = tag.find(q, pos);
        if (end == string_view::npos)
            return {};
        return htmlDecode(tag.substr(pos, end - pos));
    }
    auto end = tag.find_first_of(" \t\r\n>", pos);
    return htmlDecode(tag.substr(pos, end - pos));
}

inline string stripSimpleTags(string_view src) {
    string out;
    out.reserve(src.size());
    bool inTag = false;
    for (char c : src) {
        if (c == '<') {
            inTag = true;
            continue;
        }
        if (c == '>') {
            inTag = false;
            continue;
        }
        if (!inTag)
            out += c;
    }
    return out;
}

// Compiled Twine HTML -> Story lines:
//   label:<passage-name>
//   text:<line>
//   choice:<label>|<target>
inline bool compileTwine(string_view html, vector<string> &outLines, string &outTitle,
                         string &outStart) {
    outLines.clear();
    outTitle.clear();
    outStart.clear();
    size_t sd = html.find("<tw-storydata");
    if (sd == string_view::npos)
        return false;
    size_t sdEnd = html.find('>', sd);
    if (sdEnd == string_view::npos)
        return false;
    string_view sdTag = html.substr(sd, sdEnd - sd + 1);
    outTitle = xmlAttr(sdTag, "name");
    string startPid = xmlAttr(sdTag, "startnode");

    struct Passage {
        string pid, name, body;
    };
    vector<Passage> passages;
    size_t pos = sdEnd + 1;
    while (passages.size() < 4096) {
        size_t open = html.find("<tw-passagedata", pos);
        if (open == string_view::npos)
            break;
        size_t openEnd = html.find('>', open);
        if (openEnd == string_view::npos)
            break;
        size_t close = html.find("</tw-passagedata>", openEnd + 1);
        if (close == string_view::npos)
            break;
        string_view tag = html.substr(open, openEnd - open + 1);
        Passage p;
        p.pid = xmlAttr(tag, "pid");
        p.name = xmlAttr(tag, "name");
        p.body = htmlDecode(html.substr(openEnd + 1, close - (openEnd + 1)));
        if (outStart.empty() || (!startPid.empty() && p.pid == startPid))
            outStart = p.name;
        passages.push_back(std::move(p));
        pos = close + 17;
    }
    if (passages.empty())
        return false;

    auto emitPassage = [&](const Passage &p) {
        outLines.push_back("@label " + p.name);
        string body = p.body;
        string textBuf;
        vector<pair<string, string>> links;
        size_t i = 0;
        while (i < body.size()) {
            if (i + 1 < body.size() && body[i] == '[' && body[i + 1] == '[') {
                size_t end = body.find("]]", i + 2);
                if (end != string::npos) {
                    string raw = body.substr(i + 2, end - (i + 2));
                    string label = raw, target = raw;
                    if (auto arrow = raw.find("->"); arrow != string::npos) {
                        label = raw.substr(0, arrow);
                        target = raw.substr(arrow + 2);
                    } else if (auto bar = raw.find('|'); bar != string::npos) {
                        label = raw.substr(0, bar);
                        target = raw.substr(bar + 1);
                    } else if (auto back = raw.find("<-"); back != string::npos) {
                        target = raw.substr(0, back);
                        label = raw.substr(back + 2);
                    }
                    links.emplace_back(label, target);
                    i = end + 2;
                    continue;
                }
            }
            textBuf += body[i++];
        }
        // Clean inline HTML/macro wrappers while keeping readable text.
        string cleaned = stripSimpleTags(textBuf);
        size_t linePos = 0;
        string combined;
        while (linePos <= cleaned.size()) {
            size_t nl = cleaned.find('\n', linePos);
            string ln = nl == string::npos ? cleaned.substr(linePos)
                                           : cleaned.substr(linePos, nl - linePos);
            while (!ln.empty() && (ln.back() == '\r' || ln.back() == ' ' || ln.back() == '\t'))
                ln.pop_back();
            size_t a = ln.find_first_not_of(" \t");
            if (a != string::npos) {
                ln = ln.substr(a);
                if (!combined.empty())
                    combined += '\n';
                combined += ln;
            }
            if (nl == string::npos)
                break;
            linePos = nl + 1;
        }
        if (!combined.empty())
            outLines.push_back("@text " + combined);
        for (auto &[lbl, tgt] : links)
            outLines.push_back("@choice " + lbl + "\t" + tgt);
        outLines.push_back("@stop");
    };

    for (const auto &p : passages)
        if (p.name == outStart)
            emitPassage(p);
    for (const auto &p : passages)
        if (p.name != outStart)
            emitPassage(p);
    return !outLines.empty();
}
} // namespace story_extra

struct Twine : CompiledStory {
    bool compile(const string &content) override {
        string startName;
        if (!story_extra::compileTwine(content, lines, title, startName))
            return false;
        indexLabels();
        pc = 0;
        if (!startName.empty()) {
            if (auto it = labels.find(lower(trim(startName))); it != labels.end())
                pc = it->second;
        }
        return !lines.empty();
    }
};
} // namespace
} // namespace ocha::playback
