#pragma once
#include "documents.hpp"
#include "runtime/reader.hpp"

namespace vnmaker {
struct Machine {
    static constexpr int width = 1280, height = 720;
    struct Frame {
        Json data;
        size_t pc = 0;
        map<string, size_t> labels;
        bool messageBox = false;
    };
    struct Target {
        string label, scene, event;
    };
    const Resources *files = nullptr;
    vector<Frame> calls;
    vector<Choice> choices;
    vector<Target> targets;
    map<string, int> actors;
    map<string, string> names;
    Bookmark mark;
    Scene scene;
    string text;
    bool ended = false;
    unsigned loads = 0;
    size_t total = 0;

    bool enter(const string &key, bool sub = false) {
        if (++loads > 1024 || calls.size() >= 24)
            return false;
        Frame next;
        if (!document(*files, key, next.data))
            return false;
        if (sub) {
            if (get(next.data, "category").s != "commonEvents")
                return false;
            Json body = get(next.data, "data");
            next.data = std::move(body);
        } else if (get(next.data, "type").s != "vn.scene")
            return false;
        auto &commands = get(next.data, "commands");
        if (commands.arr.empty() || (total += commands.arr.size()) > 300000)
            return false;
        for (size_t i = 0; i < commands.arr.size(); ++i) {
            auto &cmd = commands.arr[i];
            if (sub && get(cmd, "id").s == "gs.CreateMessageArea")
                next.messageBox = true;
            if (get(cmd, "id").s == "gs.Label")
                next.labels.emplace(get(get(cmd, "params"), "name").s, i + 1);
        }
        if (!sub)
            calls.clear();
        calls.push_back(std::move(next));
        return true;
    }
    bool jump(const string &label) {
        if (calls.empty())
            return false;
        auto &context = calls.back();
        auto it = context.labels.find(label);
        if (it == context.labels.end())
            return false;
        context.pc = it->second;
        return true;
    }
    string speaker(const string &key) {
        if (key.empty())
            return {};
        auto [it, inserted] = names.try_emplace(key);
        if (inserted) {
            Json person;
            if (document(*files, key, person))
                it->second = localized(person, get(get(person, "data"), "name"));
        }
        return it->second;
    }
    bool addChoice(const Json &doc, const Json &p) {
        if (p.get("enabled") && get(p, "enabled").str() == "0")
            return true;
        auto label = localized(doc, get(p, "text"));
        const auto &action = get(p, "action");
        if (label.empty() || targets.size() >= 8)
            return false;
        Target target{get(action, "label").s, uid(get(action, "scene")),
                      get(action, "commonEventId").s};
        if (target.label == "null")
            target.label.clear();
        if (target.label.empty())
            target.label = get(p, "label").s;
        if (target.label.empty() && target.scene.empty() && target.event.empty() &&
            get(action, "type").n != 0)
            return false;
        choices.push_back({label, int(targets.size())});
        targets.push_back(std::move(target));
        return true;
    }

    bool step(int answer = -1) {
        text.clear();
        scene.voice.clear();
        scene.effect.clear();
        scene.stopEffect = false;
        scene.fadeMs = scene.motionMs = scene.shakeMs = 0;
        if (!choices.empty()) {
            if (answer < 0 || size_t(answer) >= targets.size() || mark.count >= mark.answers.size())
                return false;
            mark.answers[mark.count++] = u8(answer);
            auto target = targets[answer];
            choices.clear();
            targets.clear();
            if (!target.scene.empty() && !enter(target.scene))
                return false;
            if (!target.label.empty() && !jump(target.label))
                return false;
            if (!target.event.empty() && !enter(target.event, true))
                return false;
        } else if (answer >= 0)
            return false;
        for (unsigned budget = 4096; budget && !calls.empty(); --budget) {
            auto &frame = calls.back();
            auto &commands = get(frame.data, "commands").arr;
            if (frame.pc >= commands.size()) {
                calls.pop_back();
                continue;
            }
            const auto &cmd = commands[frame.pc++];
            const auto &op = get(cmd, "id").s;
            const auto &p = get(cmd, "params");
            if (get(cmd, "disabled").b)
                continue;
            if (!choices.empty() && op != "vn.Choice" && op != "vn.ShowChoices" && op != "gs.Comment")
                return false;
            if (op == "gs.Label" || op == "gs.Comment" || op == "gs.WaitCommand" ||
                op == "gs.ClearMessage" || op == "gs.MessageSettings" ||
                op == "gs.ChangeTextSettings" || op == "gs.ColorText" ||
                op == "vn.MessageBoxVisibility" || op == "gs.CreateMessageArea" ||
                op == "gs.SetTargetMessage" || op == "gs.EraseText" || op == "gs.BlendText")
                continue;
            if (op == "gs.ShowText" || op == "gs.ShowMessage") {
                text = localized(frame.data, get(p, op == "gs.ShowText" ? "text" : "message"));
                if (text.empty() || (op == "gs.ShowText" && text.starts_with("{GT:"))) {
                    text.clear();
                    continue;
                }
                auto name = speaker(get(p, "characterId").s);
                if (!name.empty())
                    text = name + "「" + text + "」";
                scene.voice = resource(*files, get(p, "voice"), "Audio/Voices");
                ++mark.page;
                return true;
            }
            if (op == "vn.Choice") {
                if (!addChoice(frame.data, p))
                    return false;
            } else if (op == "vn.ShowChoices") {
                if (choices.empty())
                    return false;
                ++mark.page;
                return true;
            } else if (op == "gs.JumpToLabel") {
                if (!jump(get(p, "name").s))
                    return false;
            } else if (op == "vn.ChangeScene") {
                if (!enter(uid(get(p, "scene"))))
                    return false;
            } else if (op == "gs.CallCommonEvent") {
                if (!enter(get(p, "commonEventId").s, true))
                    return false;
            } else if (op == "vn.ChangeBackground") {
                scene.background = resource(*files, get(p, "graphic"), "Graphics/Backgrounds");
                scene.fadeMs = int(clamp(get(p, "duration").n, 0., 600.) * 1000 / 60);
            } else if (op == "gs.ShowPicture" || op == "gs.ErasePicture") {
                int slot = int(clamp(get(p, "number").n, 0., 511.));
                if (op == "gs.ErasePicture")
                    scene.sprites.erase(slot);
                else {
                    auto &sp = scene.sprites[slot];
                    sp.file = resource(*files, get(p, "graphic"), "Graphics/Pictures");
                    sp.x = float(get(get(p, "position"), "x").n);
                    sp.y = float(get(get(p, "position"), "y").n);
                }
            } else if (op == "vn.CharacterJoinScene" || op == "vn.CharacterExitScene" ||
                       op == "vn.CharacterChangeExpression") {
                auto character = get(p, "characterId").s;
                auto slot = actors.try_emplace(character, int(actors.size()) + 512).first->second;
                if (op == "vn.CharacterExitScene")
                    scene.sprites.erase(slot);
                else {
                    auto id = get(p, "expressionId").s;
                    Json actor, expression;
                    if (id.empty() && document(*files, character, actor))
                        id = get(get(actor, "data"), "defaultExpressionId").s;
                    if (document(*files, id, expression)) {
                        const auto &data = get(expression, "data");
                        auto &sp = scene.sprites[slot];
                        sp.file = resource(*files, get(data, "graphic"), "Graphics/Characters");
                        sp.centered = true;
                        sp.x = 640;
                        sp.y = 720;
                    }
                }
            } else if (op == "gs.PlayMusic")
                scene.music = resource(*files, get(p, "music"), "Audio/Music");
            else if (op == "gs.StopMusic")
                scene.music.clear();
            else if (op == "gs.PlaySound")
                scene.effect = resource(*files, get(p, "sound"), "Audio/Sounds");
            else if (op == "gs.StopSound")
                scene.stopEffect = true;
            else if (op == "gs.ShowImageMap" && frame.messageBox) {
                // The reader provides its own message box and navigation. Never
                // discard an image map that returns a decision to the script.
                for (auto &spot : get(p, "hotspots").arr) {
                    const auto &finish = get(get(spot, "data"), "finish");
                    if (finish.type != Json::Bool || finish.b)
                        return false;
                }
            } else
                return false;
        }
        ended = calls.empty();
        return false;
    }
    bool restore(const Resources &arc, const string &entry, const Bookmark &saved) {
        files = &arc;
        if (!saved.page || saved.page > 100000 || saved.count > saved.answers.size() || !enter(entry))
            return false;
        while (mark.page < saved.page) {
            if (!choices.empty() && mark.count >= saved.count)
                return false;
            if (!step(choices.empty() ? -1 : saved.answers[mark.count]))
                return false;
        }
        return mark.count == saved.count;
    }
};

struct Runtime : Reader<Machine> {
    Runtime() : Reader("vnmaker") {}
    int onParse(ocha_session env) {
        stop();
        string selected = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(selected.c_str()))
            return OCHA_DECLINED;
        auto pos = lower(selected).rfind("data/");
        if (pos == selected.npos)
            return OCHA_DECLINED;
        string root = selected.substr(0, pos);
        path = ocha_data_dir(env);
        for (auto ext :
             {".json", ".json.js", ".png", ".jpg", ".webp", ".bmp", ".jpeg", ".ogg", ".wav"}) {
            auto files = ocha_list_files(env, ext);
            char name[1025];
            while (ocha_next_path(&files, name, sizeof(name)) > 0) {
                if (!ocha_valid_path(name) || !string_view(name).starts_with(root))
                    continue;
                string key = resourceName(name + root.size());
                if (!key.starts_with("data/") && !key.starts_with("resources/") &&
                    !key.starts_with("audio/") && !key.starts_with("graphics/"))
                    continue;
                auto file = path + "/" + name;
                auto bytes = fileSize(file);
                if (!bytes || bytes > UINT32_MAX)
                    continue;
                if (!arc.files.emplace(key, Entry{file, 0, u32(bytes)}).second)
                    return ocha_index_only(env, "项目内有同名文件");
                if (key.starts_with("data/"))
                    arc.fingerprint ^= ocha::runtime::fnv1a(reinterpret_cast<const u8 *>(key.data()),
                                                            u32(key.size())) ^
                                       u32(bytes);
            }
        }
        title = ocha_get(env, OCHA_FIELD_TITLE);
        entry = startScene(arc, title);
        if (entry.empty())
            return ocha_index_only(env, "未找到项目设置指定的起始场景");
        if (!player.restore(arc, entry, Bookmark{1}))
            return ocha_index_only(env, "起始场景或公共事件未能到达原生支持的对话或选项");
        ocha_set(env, OCHA_FIELD_RUNTIME, "Visual Novel Maker");
        ocha_set(env, OCHA_FIELD_METADATA, entry.c_str());
        ocha_set(env, OCHA_FIELD_TITLE, title.c_str());
        return OCHA_READY;
    }
};
} // namespace vnmaker
