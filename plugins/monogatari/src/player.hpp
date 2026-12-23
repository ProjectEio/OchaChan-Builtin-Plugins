#pragma once
#include "literals.hpp"
#include "web.hpp"
#include "runtime/reader.hpp"
#include <memory>

namespace monogatari {
struct Machine {
    static constexpr int width = 1280, height = 720;
    struct Cursor {
        const Value *block;
        size_t next;
        bool subroutine;
    };
    unique_ptr<Script> script;
    vector<Cursor> frames;
    map<string, int> layers;
    vector<const Value *> actions;
    vector<Choice> choices;
    const Value *prompt = nullptr;
    Bookmark mark;
    Scene scene;
    string text;
    bool ended = false;
    unsigned instructions = 0;

    static string field(const Value *value, const string &key) {
        auto item = value ? value->get(key) : nullptr;
        return item ? item->s : "";
    }
    string asset(const string &group, const string &key) const {
        auto groupIt = script->assets.find(group);
        auto file = groupIt == script->assets.end() ? "" : field(&groupIt->second, key);
        if (file.empty())
            file = key;
        string folder = "assets/" + group;
        if (script->legacy) {
            if (group == "scenes") folder = "img/scenes";
            else if (group == "images") folder = "img";
            else if (group == "sounds") folder = "audio/sound";
            else if (group == "voices") folder = "audio/voice";
            else folder = "audio/" + group;
        }
        auto path = resourceName(folder + "/" + file);
        if ((group == "music" || group == "sounds" || group == "voices") &&
            (path.ends_with(".ogg") || path.ends_with(".wav")))
            path.resize(path.size() - 4);
        return path;
    }
    bool go(const string &name, bool call) {
        auto label = script->labels.get(name);
        if (!label || label->type != Value::Array || frames.size() >= 64)
            return false;
        if (!call) {
            while (!frames.empty() && !frames.back().subroutine)
                frames.pop_back();
            if (!frames.empty())
                frames.pop_back();
        }
        frames.push_back({label, 0, true});
        return true;
    }
    bool choose(const Value &menu) {
        for (auto &[key, value] : menu.obj) {
            if (key == "Dialog")
                continue;
            auto label = field(&value, "Text");
            auto action = value.get("Do");
            if (label.empty() || !action || value.get("Condition") || actions.size() >= 8 ||
                (action->type != Value::String && action->type != Value::Array))
                return false;
            choices.push_back({label, int(actions.size())});
            actions.push_back(action);
        }
        return !choices.empty();
    }
    string expand(const string &line) const {
        string out;
        size_t p = 0;
        while (p < line.size()) {
            auto begin = line.find("{{", p);
            if (begin == line.npos) {
                out += line.substr(p);
                break;
            }
            auto end = line.find("}}", begin + 2);
            if (end == line.npos) {
                out += line.substr(p);
                break;
            }
            out += line.substr(p, begin - p);
            auto value = script->variables.find(line.substr(begin + 2, end - begin - 2));
            if (value != script->variables.end())
                out += value->second.str();
            if (out.size() > (1u << 20))
                return {};
            p = end + 2;
        }
        return out;
    }
    void say(const string &line) {
        auto sep = line.find(' ');
        const string key = line.substr(0, sep);
        auto name = field(script->characters.get(key), script->legacy ? "Name" : "name");
        if (sep != string::npos && !name.empty())
            text = name + "「" + line.substr(sep + 1) + "」";
        else
            text = line.starts_with("centered ") ? line.substr(9) : line;
    }
    bool command(const string &line) {
        if (line.empty())
            return true;
        string words[5];
        size_t begin = 0;
        for (auto &word : words) {
            begin = line.find_first_not_of(" \t", begin);
            if (begin == line.npos)
                break;
            auto last = line.find_first_of(" \t", begin);
            word = line.substr(begin, last - begin);
            begin = last;
        }
        const auto &[op, kind, key, fourth, fifth] = words;
        if (script->legacy) {
            if (op == "scene")
                return command("show scene" + line.substr(op.size()));
            if ((op == "show" || op == "hide") && kind != "character" &&
                script->characters.get(kind))
                return command(op + " character" + line.substr(op.size()));
        }
        if (op == "jump" || op == "call")
            return go(kind, op == "call");
        if (op == "return") {
            while (!frames.empty() && !frames.back().subroutine)
                frames.pop_back();
            if (!frames.empty())
                frames.pop_back();
            return true;
        }
        if (op == "end") {
            frames.clear();
            return true;
        }
        if (op == "show" || op == "hide") {
            const bool show = op == "show";
            if (kind == "message") {
                if (!show)
                    return true;
                const auto *card = script->messages.get(key);
                text = field(card, "title");
                auto body = field(card, "body");
                bool tag = false;
                for (char c : body) {
                    if (c == '<')
                        tag = true;
                    if (!tag && c != '\t')
                        text += c;
                    if (c == '>')
                        tag = false;
                }
                return !text.empty();
            }
            // Decorative particle presets are not story control instructions.
            if (kind == "particles")
                return true;
            if (kind == "scene" || kind == "background") {
                const auto file = show ? asset("scenes", key) : string{};
                if (kind == "scene")
                    scene.setBackground(file);
                else
                    scene.background = file;
            } else if (kind == "character" || kind == "image") {
                const auto id = kind + "/" + key;
                if (layers.size() >= 128 && !layers.count(id))
                    return false;
                int layer = layers.try_emplace(id, int(layers.size()) + 1).first->second;
                if (!show)
                    scene.sprites.erase(layer);
                else {
                    Sprite sp;
                    sp.centered = true;
                    sp.x = line.find(" left") != line.npos    ? 275
                           : line.find(" right") != line.npos ? 1005
                                                              : 640;
                    sp.y = 720;
                    if (kind == "image")
                        sp.file = asset("images", key);
                    else {
                        auto person = script->characters.get(key);
                        if (!person)
                            return false;
                        string folder = field(person, script->legacy ? "Directory" : "directory");
                        string image = field(person->get(script->legacy ? "Images" : "sprites"), fourth);
                        if (image.empty())
                            return false;
                        string prefix = script->legacy ? "img/characters/" : "assets/characters/";
                        sp.file = resourceName(prefix +
                                               (folder.empty() ? "" : folder + "/") + image);
                    }
                    scene.sprites[layer] = std::move(sp);
                }
            } else
                return false;
            if (line.find("fade") != line.npos)
                scene.fadeMs = 400;
            if (line.find("shake") != line.npos) {
                scene.shakeMs = 400;
                scene.shakeX = 12;
            }
            return true;
        }
        if (op == "play" || op == "stop") {
            const bool play = op == "play";
            if (kind == "music")
                scene.music = play ? asset("music", key) : "";
            else if (kind == "voice")
                scene.voice = play ? asset("voices", key) : "";
            else if (kind == "sound") {
                scene.effect = play ? asset("sounds", key) : "";
                scene.stopEffect = !play;
            } else
                return false;
            return true;
        }
        if (op == "wait" || op == "pause" || op == "clear")
            return true;
        if (op == "run" || op == "display" || op == "animate" || op == "notify")
            return false;
        say(line);
        return true;
    }
    bool step(int answer = -1) {
        if (ended)
            return false;
        text.clear();
        scene.voice.clear();
        scene.effect.clear();
        scene.stopEffect = false;
        scene.fadeMs = scene.shakeMs = 0;
        if (prompt) {
            if (!choose(*prompt))
                return false;
            prompt = nullptr;
        } else if (!choices.empty()) {
            if (answer < 0 || size_t(answer) >= actions.size() || mark.count >= mark.answers.size() ||
                frames.size() >= 64)
                return false;
            mark.answers[mark.count++] = u8(answer);
            frames.push_back({actions[answer], 0, false});
            actions.clear();
            choices.clear();
        } else if (answer >= 0)
            return false;
        unsigned budget = 4096;
        while (text.empty() && choices.empty()) {
            if (frames.empty()) {
                ended = true;
                return false;
            }
            if (!--budget || ++instructions > 500000)
                return false;
            auto &frame = frames.back();
            const auto *node = frame.block->type == Value::Array ? frame.block->at(frame.next++)
                               : frame.next++ == 0               ? frame.block
                                                                 : nullptr;
            if (!node) {
                frames.pop_back();
                continue;
            }
            if (node->type == Value::String) {
                if (!command(node->s))
                    return false;
            } else if (auto fn = node->get("Function")) {
                auto index = fn->get("Apply");
                if (!index || index->type != Value::Number || index->n < 0 ||
                    index->n >= script->updates.size() || floor(index->n) != index->n)
                    return false;
                const auto &op = script->updates[size_t(index->n)];
                auto src = script->variables.find(op.source);
                if (src == script->variables.end() || src->second.type != Value::Number)
                    return false;
                Value result = src->second;
                result.n += op.delta;
                if (!isfinite(result.n))
                    return false;
                script->variables[op.destination] = std::move(result);
            } else if (auto menu = node->get("Choice")) {
                auto question = field(menu, "Dialog");
                if (!question.empty()) {
                    say(question);
                    prompt = menu;
                } else if (!choose(*menu))
                    return false;
            } else
                return false;
        }
        text = expand(text);
        for (auto &option : choices)
            option.label = expand(option.label);
        ++mark.page;
        return true;
    }
    bool restore(const Resources &arc, const string &entry, const Bookmark &saved) {
        if (!saved.page || saved.page > 100000 || saved.count > saved.answers.size())
            return false;
        auto bytes = arc.read(entry, 12u << 20);
        script = make_unique<Script>();
        auto storage = arc.read("js/storage.js", 1u << 20);
        if (!storage.empty() &&
            !script->load({reinterpret_cast<const char *>(storage.data()), storage.size()}, true))
            return false;
        if (bytes.empty() ||
            !script->load({reinterpret_cast<const char *>(bytes.data()), bytes.size()}) ||
            !go("Start", false))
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
    Runtime() : Reader("monogatari") {}
    int onParse(ocha_session env) {
        stop();
        string selected = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(selected.c_str()) || !lower(selected).ends_with("js/script.js"))
            return ocha_index_only(env, "未找到 Monogatari 剧本");
        constexpr string_view scriptPath = "js/script.js";
        const string root = selected.substr(0, selected.size() - scriptPath.size());
        path = ocha_data_dir(env);
        if (ocha_has_capability(env, OCHA_CAP_LOCAL_WEB) && browserProject(path + "/" + root))
            return OCHA_DECLINED;
        entry = "js/script.js";
        for (const char *ext :
             {".js", ".png", ".webp", ".bmp", ".jpg", ".jpeg", ".ogg", ".wav", ".ttf"}) {
            auto list = ocha_list_files(env, ext);
            char name[1025];
            while (ocha_next_path(&list, name, sizeof(name)) > 0) {
                if (!ocha_valid_path(name) || !string_view(name).starts_with(root))
                    continue;
                auto rel = resourceName(name + root.size());
                if (rel != entry && rel != "js/storage.js" && !rel.starts_with("assets/") &&
                    !rel.starts_with("img/") && !rel.starts_with("audio/"))
                    continue;
                auto absolute = path + "/" + name;
                auto length = fileSize(absolute);
                if (!length || length > UINT32_MAX)
                    continue;
                arc.files[rel] = Entry{absolute, 0, u32(length)};
                if (rel.ends_with(".ttf") && arc.font.empty() && length <= (32u << 20)) {
                    arc.font = absolute;
                    arc.fontSize = u32(length);
                }
            }
        }
        if (!player.restore(arc, entry, Bookmark{1}))
            return ocha_index_only(env, "未能解析静态标签、分支或首段对话，动态脚本需要原运行时");
        auto bytes = arc.read(entry, 12u << 20);
        arc.fingerprint = ocha::runtime::fnv1a(bytes.data(), u32(bytes.size()));
        auto defaults = arc.read("js/storage.js", 1u << 20);
        arc.fingerprint ^= ocha::runtime::fnv1a(defaults.data(), u32(defaults.size()));
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "Monogatari");
        return OCHA_READY;
    }
};
} // namespace monogatari
