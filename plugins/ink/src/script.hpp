#pragma once
#include "json_mini.hpp"
#include "compiled_story.hpp"

namespace ocha::playback {
namespace {
namespace ink_json {
// Compiled Ink JSON -> linear labelled intermediate representation.
inline void collectInkContainer(const json_mini::Value &node, const string &name,
                                vector<string> &outLines, int depth = 0) {
    if (depth > 32 || node.type != json_mini::Value::Array)
        return;
    outLines.push_back("@label " + name);
    bool inEval = false, inStr = false;
    string textBuf, evalStr;
    vector<pair<string, string>> pendingChoices;
    vector<pair<string, const json_mini::Value *>> subContainers;

    auto flushText = [&]() {
        while (!textBuf.empty() &&
               (textBuf.back() == '\n' || textBuf.back() == '\r' || textBuf.back() == ' '))
            textBuf.pop_back();
        size_t a = textBuf.find_first_not_of("\n\r \t");
        if (a != string::npos)
            outLines.push_back("@text " + textBuf.substr(a));
        textBuf.clear();
    };
    auto flushChoices = [&]() {
        for (auto &[lbl, tgt] : pendingChoices)
            outLines.push_back("@choice " + lbl + "\t" + tgt);
        pendingChoices.clear();
    };

    for (size_t i = 0; i < node.arr.size(); ++i) {
        const auto &el = node.arr[i];
        if (el.type == json_mini::Value::String) {
            const string &s = el.s;
            if (s == "ev") {
                inEval = true;
                evalStr.clear();
            } else if (s == "/ev") {
                inEval = false;
            } else if (s == "str") {
                inStr = true;
                evalStr.clear();
            } else if (s == "/str") {
                inStr = false;
            } else if (s == "done" || s == "end") {
                flushText();
                flushChoices();
                outLines.push_back("@stop");
            } else if (s == "out" && !evalStr.empty()) {
                textBuf += evalStr;
                evalStr.clear();
            } else if (s.starts_with("^")) {
                if (inEval && inStr)
                    evalStr += s.substr(1);
                else if (!inEval)
                    textBuf += s.substr(1);
            } else if (s == "\n" && !inEval) {
                if (!textBuf.empty() && textBuf.back() != '\n')
                    textBuf += '\n';
            }
        } else if (el.type == json_mini::Value::Object) {
            if (const auto *div = el.get("->")) {
                if (div->type == json_mini::Value::String) {
                    flushText();
                    flushChoices();
                    outLines.push_back("@goto " + div->s);
                }
            } else if (const auto *ch = el.get("*")) {
                if (ch->type == json_mini::Value::String) {
                    string lbl = evalStr.empty() ? ch->s : evalStr;
                    evalStr.clear();
                    pendingChoices.emplace_back(lbl, ch->s);
                }
            } else if (i + 1 == node.arr.size()) {
                // Final dictionary holds named knots/stitches/choice targets.
                for (const auto &[k, v] : el.obj) {
                    if (k == "#f" || k == "#n")
                        continue;
                    if (v.type == json_mini::Value::Array)
                        subContainers.emplace_back(k, &v);
                }
            }
        } else if (el.type == json_mini::Value::Array) {
            collectInkContainer(el, name + "." + to_string(i), outLines, depth + 1);
        }
    }
    flushText();
    flushChoices();
    outLines.push_back("@stop");

    for (auto &[subName, ptr] : subContainers) {
        string qualified = (name == "root" || name.empty()) ? subName : name + "." + subName;
        // Emit alias for both short stitch name ("c-0") and Ink path ("0.c-0").
        if (name == "root.0")
            outLines.push_back("@label 0." + subName);
        else if (qualified != subName)
            outLines.push_back("@label " + qualified);
        collectInkContainer(*ptr, subName, outLines, depth + 1);
    }
}

inline bool compileInk(string_view src, vector<string> &outLines) {
    outLines.clear();
    json_mini::Value doc;
    if (!json_mini::parse(src, doc) || doc.type != json_mini::Value::Object)
        return false;
    if (!doc.get("inkVersion"))
        return false;
    const auto *root = doc.get("root");
    if (!root || root->type != json_mini::Value::Array)
        return false;
    collectInkContainer(*root, "root", outLines, 0);
    return !outLines.empty();
}
} // namespace ink_json

struct Ink : CompiledStory {
    bool source = false;
    set<size_t> taken;
    string expand(const string &s) const { return story_extra::expand(vars, s, '{', '}'); }
    bool compileSource(const string &content) {
        string knot;
        size_t pos = 0;
        while (pos < content.size()) {
            size_t end = content.find('\n', pos);
            auto s = trim(content.substr(pos, end - pos));
            pos = end == string::npos ? content.size() : end + 1;
            if (s.size() > 65536 || lines.size() >= 100000) return false;
            if (s.empty() || s.starts_with("//") || s[0] == '#') continue;
            if (s.starts_with("VAR ") || s.starts_with("CONST ")) {
                if (!story_extra::assignVar(vars, s.substr(s.find(' ') + 1))) return false;
                continue;
            }
            if (s[0] == '=') {
                auto first = s.find_first_not_of("= \t"), last = s.find_last_not_of("= \t");
                if (first == string::npos) return false;
                string name = s.substr(first, last - first + 1);
                if (s.starts_with("==")) knot = name;
                else if (!knot.empty()) lines.push_back("@label " + knot + "." + name);
                lines.push_back("@label " + name);
            } else if (s[0] == '~') {
                lines.push_back("@assign " + trim(s.substr(1)));
            } else if (s[0] == '*' || s[0] == '+') {
                // Inline diverts have an explicit destination; don't silently
                // turn an unsupported nested weave into a different route.
                if (s.find("->") == string::npos) return false;
                lines.push_back("@pick " + s);
            } else {
                auto arrow = s.find("->");
                if (arrow != 0) lines.push_back("@text " + trim(s.substr(0, arrow)));
                if (arrow != string::npos) {
                    auto target = trim(s.substr(arrow + 2));
                    if (target.empty()) return false;
                    lines.push_back(target == "END" || target == "DONE" ? "@stop" : "@goto " + target);
                }
            }
        }
        return !lines.empty() && lines.size() <= 100000;
    }
    bool compile(const string &content) override {
        taken.clear();
        source = currentFile.ends_with(".ink");
        if (!(source ? compileSource(content) : ink_json::compileInk(content, lines)))
            return false;
        indexLabels();
        pc = 0;
        return !lines.empty();
    }
    bool moreChoices() override {
        return source ? pc < lines.size() && lines[pc].starts_with("@pick ")
                      : CompiledStory::moreChoices();
    }
    void selectTarget(const string &target) override {
        if (!source) { CompiledStory::selectTarget(target); return; }
        auto tab = target.find('\t');
        if (tab == string::npos) { failed = true; return; }
        taken.insert(size_t(strtoul(target.c_str(), nullptr, 10)));
        auto name = target.substr(tab + 1);
        if (name == "END" || name == "DONE") ended = true;
        else CompiledStory::selectTarget(name);
    }
    void execute(const string &line) override {
        if (source && line.starts_with("@assign ")) {
            failed = !story_extra::assignVar(vars, line.substr(8));
        } else if (source && line.starts_with("@text ")) {
            say(expand(line.substr(6)));
        } else if (source && line.starts_with("@pick ")) {
            if (line[6] == '*' && taken.count(pc - 1)) return;
            auto arrow = line.find("->", 7);
            string label = trim(line.substr(7, arrow - 7));
            if (label.starts_with("{")) {
                auto end = label.find('}');
                if (end == string::npos) { failed = true; return; }
                if (!evalSimpleCondition(label.substr(1, end - 1))) return;
                label = trim(label.substr(end + 1));
            }
            if (label.starts_with("[") && label.ends_with("]"))
                label = label.substr(1, label.size() - 2);
            option(expand(label), to_string(pc - 1) + "\t" + trim(line.substr(arrow + 2)));
        } else CompiledStory::execute(line);
    }
};
} // namespace
} // namespace ocha::playback
