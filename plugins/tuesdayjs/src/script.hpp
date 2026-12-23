#pragma once
#include "json_mini.hpp"
#include "compiled_story.hpp"

namespace ocha::playback {
namespace {
namespace story_extra {
// Tuesday JS story.json -> intermediate lines.
inline bool compileTuesday(string_view src, vector<string> &outLines, string &outTitle) {
    outLines.clear();
    json_mini::Value doc;
    if (!json_mini::parse(src, doc) || doc.type != json_mini::Value::Object)
        return false;
    if (const auto *params = doc.get("parameters")) {
        if (const auto *t = params->get("title")) {
            if (t->type == json_mini::Value::String)
                outTitle = t->s;
            else if (t->type == json_mini::Value::Object && !t->obj.empty())
                outTitle = t->obj.front().second.str();
        }
    }
    auto pickText = [](const json_mini::Value *v) -> string {
        if (!v)
            return {};
        if (v->type == json_mini::Value::String)
            return v->s;
        if (v->type == json_mini::Value::Object) {
            if (const auto *en = v->get("en"))
                return en->str();
            if (const auto *zh = v->get("zh"))
                return zh->str();
            if (!v->obj.empty())
                return v->obj.front().second.str();
        }
        return v->str();
    };
    // Tuesday JS keeps scene objects at top-level keys (excluding "parameters").
    for (const auto &[sceneKey, sceneVal] : doc.obj) {
        if (sceneKey == "parameters" || sceneVal.type != json_mini::Value::Object)
            continue;
        outLines.push_back("@label " + sceneKey);
        if (const auto *bg = sceneVal.get("background_image"))
            outLines.push_back("@bg " + pickText(bg));
        if (const auto *bgm = sceneVal.get("background_music"))
            outLines.push_back("@bgm " + pickText(bgm));
        if (const auto *dialogs = sceneVal.get("dialogs");
            dialogs && dialogs->type == json_mini::Value::Array) {
            for (const auto &d : dialogs->arr) {
                if (d.type != json_mini::Value::Object)
                    continue;
                if (const auto *bg = d.get("background_image"))
                    outLines.push_back("@bg " + pickText(bg));
                if (const auto *bgm = d.get("background_music"))
                    outLines.push_back("@bgm " + pickText(bgm));
                if (const auto *art = d.get("art");
                    art && art->type == json_mini::Value::Array && !art->arr.empty()) {
                    if (const auto *u = art->arr[0].get("url"))
                        outLines.push_back("@ch " + pickText(u));
                }
                string sp = pickText(d.get("name"));
                string tx = pickText(d.get("text"));
                if (!tx.empty())
                    outLines.push_back("@text " + (sp.empty() ? tx : sp + "「" + tx + "」"));
                if (const auto *choices = d.get("choices");
                    choices && choices->type == json_mini::Value::Array) {
                    for (const auto &c : choices->arr) {
                        string lbl = pickText(c.get("text"));
                        string tgt = pickText(c.get("go_to"));
                        if (!lbl.empty())
                            outLines.push_back("@choice " + lbl + "\t" + tgt);
                    }
                }
            }
        }
        if (const auto *go = sceneVal.get("go_to"))
            outLines.push_back("@goto " + pickText(go));
        outLines.push_back("@stop");
    }
    return !outLines.empty();
}
} // namespace story_extra

struct TuesdayJS : CompiledStory {
    bool compile(const string &content) override {
        if (!story_extra::compileTuesday(content, lines, title))
            return false;
        indexLabels();
        pc = 0;
        return !lines.empty();
    }
};
} // namespace
} // namespace ocha::playback
