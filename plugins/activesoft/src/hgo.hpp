#pragma once
#include "unit.hpp"
#include "images.hpp"
#include "wave.hpp"

namespace activesoft {
struct Routine {
    const Unit *unit = nullptr;
    u32 first = 0;
    explicit operator bool() const { return unit != nullptr; }
};
struct Program : Resources {
    map<string, Unit> modules;
    string entry;
    u32 start = 0;
    size_t scriptBytes = 0, commands = 0;
    mutable set<string> sounds;
    mutable unordered_map<string, pair<u32, u32>> pictures;
    mutable string failure;
    bool error(const string &detail) const {
        if (failure.empty())
            failure = detail;
        return false;
    }
    bool graphic(string &key) const {
        key = resourceName(key);
        if (key.empty())
            return false;
        if (!key.ends_with(".edt") && !key.ends_with(".ed8") && !key.ends_with(".sal")) {
            // SAL files are gallery thumbnails and often share a stem with
            // the full-size EDT. Only a named thumbnail selects that version.
            bool rgb = files.contains(key + ".edt"), palette = files.contains(key + ".ed8");
            if (rgb == palette)
                return error((rgb ? "图像重名 " : "缺少图像 ") + key);
            key += rgb ? ".edt" : ".ed8";
        }
        if (pictures.contains(key))
            return true;
        Image image;
        if (!files.contains(key) || !decode(*this, key, image))
            return error("无法解码图像 " + key);
        pictures.emplace(key, make_pair(image.w, image.h));
        return true;
    }
    bool sound(string &key, bool file = false) const {
        key = resourceName(key);
        if (key.ends_with(".wav"))
            key.resize(key.size() - 4);
        else if (file)
            return error("语音未指定 WAV 文件 " + key);
        if (key.empty() || !files.contains(key + ".wav"))
            return error("缺少音频 " + key + ".wav");
        if (sounds.contains(key))
            return true;
        Vorbis lib;
        Track audio(lib);
        if (!audio.open(*this, key, false) || !audio.wavSize ||
            audio.wavSize % (2 * audio.channels) || !audio.refill())
            return error("无法解码音频 " + key + ".wav");
        sounds.insert(key);
        return true;
    }
    static string script(string name) {
        name = resourceName(std::move(name));
        if (!name.ends_with(".hgo"))
            name += ".hgo";
        return name;
    }
    static Routine local(const Unit &module, const string &name) {
        auto i = module.functions.find(lower(name));
        if (i == module.functions.end() || module.functions.count(i->first) != 1)
            return {};
        return {&module, i->second};
    }
    Routine routine(const string &key, const string &label = "$main") const {
        auto unit = modules.find(script(key));
        return unit == modules.end() ? Routine{} : local(unit->second, label);
    }
    Routine function(const Unit &current, const vector<const Unit *> &imports,
                     const string &name) const {
        if (current.functions.contains(lower(name)))
            return local(current, name);
        Routine match;
        for (auto module : imports) {
            if (module == &current || !module->functions.contains(lower(name)))
                continue;
            auto found = local(*module, name);
            if (!found)
                return {};
            if (match) {
                // Independently compiled modules may export the same empty
                // callback. A second implementation is ambiguous otherwise.
                if (match.unit->code[match.first].op != 0x420 ||
                    found.unit->code[found.first].op != 0x420)
                    return {};
            } else
                match = found;
        }
        return match;
    }
    bool append(const string &file, const Bytes &bytes) {
        if (bytes.empty() || modules.size() >= 4096 || (scriptBytes += bytes.size()) > (64u << 20))
            return error("脚本大小超限或为空 " + file);
        auto [pos, added] = modules.try_emplace(script(file));
        if (!added || !pos->second.parse(bytes) || (commands += pos->second.code.size()) > 1500000)
            return error(file + " 指令或地址错误，偏移 " + to_string(pos->second.invalidAt));
        fingerprint =
            ocha::runtime::fnv1a(bytes.data(), u32(bytes.size())) ^ (fingerprint * 16777619u);
        return true;
    }
    bool parse(const Bytes &bytes, const string &label = "$main") {
        decodeImage = decode;
        entry = lower(label);
        if (!append("start", bytes))
            return false;
        auto root = routine("start", entry);
        if (!root)
            return error("入口函数缺失或重名 " + label);
        start = root.first;
        set<string> deps;
        for (auto &[name, resource] : files) {
            if (name.ends_with(".hgo") && name != "start.hgo")
                deps.insert(name);
            if (name.ends_with(".wav"))
                bindWave(resource);
        }
        for (const auto &name : deps)
            if (!append(name, read(name, 16u << 20)))
                return false;
        return true;
    }
};
} // namespace activesoft
