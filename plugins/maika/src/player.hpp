#pragma once
#include "runtime/reader.hpp"
#include "package.hpp"
namespace maika {
using namespace ocha::playback;

// TWO / ADB opcode and byte offset layout documented in
// yy487/VisualNoveltools, MAIKA/兄妹～ふたり～/akb_op.py.
struct Command {
    u32 op = 0, jump = 0, depth = 0;
    string value;
    vector<Choice> items;
};
struct Script : Resources {
    vector<Command> commands;
    set<string> checked;
    u64 total = 0;

    bool resource(string &key, bool image) {
        key = resourceName(key);
        if (!ocha_valid_path(key.c_str()))
            return false;
        string ext = image ? ".bmp" : ".wav";
        if (!key.ends_with(ext))
            key += ext;
        auto pos = files.find(key);
        if (pos == files.end())
            return false;
        auto name = key;
        if (!image)
            key.resize(key.size() - 4);
        if (!checked.insert(name).second)
            return true;
        total += pos->second.size;
        if (total > 256u << 20)
            return false;
        if (image) {
            Image frame;
            return loadBitmap(pos->second.read(), frame);
        }
        Vorbis v;
        Track track(v);
        return track.open(*this, key, false) && track.channels &&
               track.wavSize % (2 * track.channels) == 0 && track.refill();
    }
    static bool message(string &s) {
        if (!s.starts_with("KDKF"))
            return false;
        auto ctrl = s.find("\\I", 4);
        if (ctrl == string::npos || ctrl == 4 || ctrl > 68 || ctrl + 2 >= s.size())
            return false;
        auto alnum = [](char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        };
        for (size_t i = 4; i < ctrl; i++)
            if (!alnum(s[i]) && s[i] != '_')
                return false;
        auto end = ctrl + 2;
        while (end < s.size() && alnum(s[end]))
            ++end;
        if (end == ctrl + 2 || end == s.size())
            return false;
        s.erase(0, end);
        if (s.starts_with("【")) {
            auto close = s.find("】", 3);
            if (close == string::npos || close == 3 || close + 3 == s.size())
                return false;
            s = s.substr(3, close - 3) + "\n" + s.substr(close + 3);
        }
        return s.find('\\') == string::npos;
    }
    bool parse(const Bytes &bytes) {
        if (bytes.empty())
            return false;
        size_t at = 0;
        unordered_map<u32, u32> labels;
        auto stringArg = [&](string &s) {
            if (at >= bytes.size())
                return false;
            string_view src(reinterpret_cast<const char *>(&bytes[at]), bytes.size() - at);
            auto len = src.find('\0');
            if (!len || len > 4096)
                return false;
            s = utf8(src.substr(0, len));
            at += len + 1;
            return s.find("\xef\xbf\xbd") == string::npos &&
                   none_of(s.begin(), s.end(), [](u8 c) { return c < 32; });
        };
        bool hasText = false;
        while (at < bytes.size()) {
            if (bytes.size() - at < 2 || commands.size() >= 50000)
                return false;
            labels.emplace(u32(at), u32(commands.size()));
            auto &cmd = commands.emplace_back();
            cmd.op = le16(&bytes[at]);
            at += 2;
            switch (cmd.op) {
            case 0:
                if (!stringArg(cmd.value) || !message(cmd.value))
                    return false;
                hasText = true;
                break;
            case 2:
                if (bytes.size() - at < 4)
                    return false;
                cmd.jump = le(&bytes[at]);
                at += 4;
                break;
            case 6:
                for (;;) {
                    if (bytes.size() - at < 2)
                        return false;
                    unsigned item = le16(&bytes[at]);
                    at += 2;
                    if (item == 7)
                        break;
                    if (item != 1 || bytes.size() - at < 4 || cmd.items.size() >= 12)
                        return false;
                    auto target = le(&bytes[at]);
                    at += 4;
                    string s;
                    if (target >= bytes.size() || !stringArg(s) || s.find('\\') != string::npos)
                        return false;
                    cmd.items.push_back({std::move(s), int(target)});
                }
                if (cmd.items.empty())
                    return false;
                break;
            case 0x26:
            case 0x2b:
            case 0x35:
                if (!stringArg(cmd.value) || !resource(cmd.value, false))
                    return false;
                break;
            case 0x46:
            case 0xc9:
            case 0xca:
            case 0x145:
                if (!stringArg(cmd.value) || !resource(cmd.value, true))
                    return false;
                break;
            case 0x93:
                break;
            default:
                return false;
            }
        }
        if (!hasText || commands.back().op != 0)
            return false;
        for (size_t i = commands.size(); i-- > 0;) {
            auto &cmd = commands[i];
            auto resolve = [&](auto &v) {
                auto it = labels.find(u32(v));
                if (it == labels.end() || it->second <= i)
                    return false;
                v = it->second;
                cmd.depth = max(cmd.depth, commands[it->second].depth);
                return true;
            };
            if (cmd.op == 2) {
                if (!resolve(cmd.jump))
                    return false;
            } else if (cmd.op == 6) {
                for (auto &item : cmd.items)
                    if (!resolve(item.result))
                        return false;
                if (++cmd.depth > 256)
                    return false;
            } else if (i + 1 < commands.size())
                cmd.depth = commands[i + 1].depth;
        }
        fingerprint = ocha::runtime::fnv1a(bytes.data(), u32(bytes.size()));
        return true;
    }
};
struct Player {
    static constexpr int width = 800, height = 600;
    const Script *game = nullptr;
    Bookmark mark;
    Scene scene;
    string text;
    vector<Choice> choices;
    size_t ip = 0;
    bool ended = false;
    bool step(int choice = -1) {
        if (ended || !game)
            return false;
        if (!choices.empty()) {
            if (choice < 0 || size_t(choice) >= choices.size() || mark.count == mark.answers.size())
                return false;
            mark.answers[mark.count++] = u8(choice);
            ip = choices[choice].result;
            choices.clear();
        } else if (choice != -1)
            return false;
        scene.voice.clear();
        scene.effect.clear();
        while (ip < game->commands.size()) {
            auto &cmd = game->commands[ip++];
            switch (cmd.op) {
            case 0:
                text = cmd.value;
                ++mark.page;
                return true;
            case 2:
                ip = cmd.jump;
                break;
            case 6:
                choices = cmd.items;
                ++mark.page;
                return true;
            case 0x26:
                scene.music = cmd.value;
                break;
            case 0x2b:
                scene.effect = cmd.value;
                break;
            case 0x35:
                scene.voice = cmd.value;
                break;
            case 0x46:
                scene.setBackground(cmd.value);
                break;
            case 0xc9:
            case 0xca:
            case 0x145: {
                auto &sp = scene.sprites[int(cmd.op)];
                sp.file = cmd.value;
                sp.centered = true;
                sp.x = cmd.op == 0xc9 ? width * .25f : cmd.op == 0xca ? width * .75f : width * .5f;
                sp.y = height;
                break;
            }
            case 0x93:
                break;
            default:
                return false;
            }
        }
        ended = true;
        return false;
    }
    bool restore(const Script &p, const string &, const Bookmark &s) {
        if (!s.page || s.page > p.commands.size() || s.count > s.answers.size())
            return false;
        game = &p;
        while (mark.page < s.page) {
            if (!choices.empty() && mark.count >= s.count)
                return false;
            if (!step(choices.empty() ? -1 : s.answers[mark.count]))
                return false;
        }
        return s.count == mark.count;
    }
};
struct Runtime : Reader<Player, Script> {
    Runtime() : Reader("maika") {}
    int onParse(ocha_session env) {
        stop();
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        path = ocha_data_dir(env);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        auto base = entry.substr(0, entry.rfind('/') + 1);
        Entry main{};
        auto add = [&](string key, Entry file) {
            key = resourceName(key);
            if (!ocha_valid_path(key.c_str()) || arc.files.size() >= 8192)
                return false;
            if (key.ends_with(".adb")) {
                if (main.size || !file.size || file.size > (8u << 20))
                    return false;
                main = file;
            }
            return arc.files.emplace(key, file).second;
        };
        if (lower(entry).ends_with(".dat")) {
            auto full = path + "/" + entry;
            ocha::pack::MountedPack pack;
            if (fileSize(full) > UINT32_MAX ||
                !ocha::pack::mountArchive<ocha::pack::mountMaikaMik01>(full.c_str(), pack))
                return ocha_index_only(env, "MAIKA 当前支持 MIK01 中的单个 ADB 剧本");
            for (auto &e : pack.entries)
                if (!add(utf8(e.name), {full, u32(e.offset), u32(e.size)}))
                    return ocha_index_only(env, "MIK01 包含多个剧本或资源索引不完整");
        }
        for (auto suffix : {".adb", ".bmp", ".wav"}) {
            auto list = ocha_list_files(env, suffix);
            char f[1025];
            while (ocha_next_path(&list, f, sizeof(f)) > 0) {
                string name = f;
                if (!name.starts_with(base))
                    continue;
                if (!ocha_valid_path(f))
                    return OCHA_API_ERROR;
                auto full = path + "/" + f;
                auto size = fileSize(full);
                if (size > UINT32_MAX || !add(name.substr(base.size()), {full, 0, u32(size)}))
                    return ocha_index_only(env, "MAIKA 的剧本入口或资源不唯一");
            }
        }
        if (!arc.parse(main.read()) || !Player{}.restore(arc, entry, Bookmark{1}))
            return ocha_index_only(env, "ADB 缺少可执行对白、资源或有效的分支指令");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "MAIKA ADB");
        return OCHA_READY;
    }
};
} // namespace maika
