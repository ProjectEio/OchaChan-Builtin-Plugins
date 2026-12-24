#pragma once
#include "runtime/reader.hpp"
#include "package.hpp"
#include <charconv>

namespace nekosdk {
using namespace ocha::playback;
struct Node {
    u32 next = 0, op = 0;
    string value, voice;
    int slot = -1, width = 0, height = 0;
};
struct Script : Resources {
    map<u32, Node> nodes;
    u32 first = 0;
    string error;
    map<string, pair<int, int>> images;
    set<string> sounds;
    u64 checked = 0;

    bool checkImage(Node &node, const string &raw) {
        auto key = resourceName(raw);
        auto found = files.find(key);
        if (!key.ends_with(".bmp") || found == files.end())
            return false;
        auto [it, added] = images.try_emplace(key);
        if (added) {
            Image image;
            checked += found->second.size;
            if (checked > (256u << 20) || !loadBitmap(found->second.read(), image))
                return false;
            it->second = {int(image.w), int(image.h)};
        }
        node.value = key;
        node.width = it->second.first;
        node.height = it->second.second;
        return true;
    }
    bool checkVoice(Node &node, const string &raw) {
        if (raw.empty())
            return true;
        auto key = resourceName(raw);
        auto found = files.find(key);
        if (!key.ends_with(".wav") || key.size() == 4 || found == files.end())
            return false;
        node.voice = key.substr(0, key.size() - 4);
        if (sounds.insert(key).second) {
            checked += found->second.size;
            Vorbis lib;
            Track voice(lib);
            if (checked > (256u << 20) || !voice.open(*this, node.voice, false) ||
                voice.wavSize % (voice.channels * 2) || !voice.refill())
                return false;
        }
        return true;
    }
    bool position(Node &node, const string &command) {
        string_view name = node.op == 13 ? "[立ち絵ロード]" : "[立ち絵削除]";
        if (!command.starts_with(name))
            return false;
        string_view s(command);
        constexpr string_view label = "位置:";
        auto pos = s.find(label);
        if (pos == s.npos)
            return false;
        s.remove_prefix(pos + label.size());
        auto end = s.data() + s.size();
        auto [p, ec] = from_chars(s.data(), end, node.slot);
        return ec == errc{} && node.slot >= 0 && node.slot < 7 &&
               (p == end || *p == ' ' || *p == '/' || *p == '\r' || *p == '\n');
    }
    // ADVSCRIPT2 stores a 212-byte header and 33 length-prefixed Shift-JIS
    // fields per node. The first record is the entry. next_id is not an index.
    bool compile(const Bytes &b) {
        if (b.size() < 23 || memcmp(b.data(), "NEKOSDK_ADVSCRIPT2", 19))
            return false;
        u32 count = le(b.data() + 19);
        if (!count || count > 50000 || count > (b.size() - 23) / (212 + 33 * 4))
            return false;
        first = le(b.data() + 23);
        size_t p = 23;
        for (u32 i = 0; i < count; ++i) {
            error = "ADVSCRIPT2 节点记录损坏或重复";
            if (b.size() - p < 212)
                return false;
            auto id = le(b.data() + p);
            auto [it, fresh] = nodes.try_emplace(id);
            if (!fresh)
                return false;
            auto &node = it->second;
            node.op = le(b.data() + p + 12);
            node.next = le(b.data() + p + 144);
            p += 212;
            array<string, 4> s;
            for (unsigned col = 0; col < 33; ++col) {
                if (b.size() - p < 4)
                    return false;
                u32 n = le(b.data() + p);
                p += 4;
                if (n > b.size() - p || n > 32768)
                    return false;
                if (col < s.size() && n) {
                    string_view data((const char *)b.data() + p, n);
                    while (!data.empty() && !data.back())
                        data.remove_suffix(1);
                    if (data.find('\0') != data.npos)
                        return false;
                    s[col] = utf8(data);
                    if (s[col].find("\xef\xbf\xbd") != string::npos)
                        return false;
                }
                p += n;
            }
            error =
                "ADVSCRIPT2 节点 " + to_string(id) + " 缺少资源或未支持指令 " + to_string(node.op);
            switch (node.op) {
            case 5:
                if (s[2].empty() || !checkVoice(node, s[3]))
                    return false;
                node.value = s[1].empty() ? s[2] : s[1] + "\n" + s[2];
                erase(node.value, '\r');
                if (node.value.empty())
                    return false;
                break;
            case 10:
            case 11:
                if (!checkImage(node, s[1]))
                    return false;
                break;
            case 13:
                if (!position(node, s[0]) || !checkImage(node, s[1]))
                    return false;
                break;
            case 14:
                if (!position(node, s[0]))
                    return false;
                break;
            case 21:
                break;
            default:
                return false;
            }
        }
        error = "ADVSCRIPT2 存在多余数据、环路或断开的节点";
        if (p != b.size())
            return false;
        set<u32> visited;
        u32 at = first;
        while (nodes.contains(at)) {
            if (!visited.emplace(at).second)
                return false;
            at = nodes.at(at).next;
        }
        if (visited.size() != nodes.size() || (at != 0 && at != UINT32_MAX))
            return false;
        fingerprint = ocha::runtime::fnv1a(b.data(), u32(b.size()));
        error.clear();
        return true;
    }
};

struct Machine {
    int width = 1280, height = 720;
    u32 next = 0;
    const Script *script = nullptr;
    Scene scene;
    Bookmark mark;
    vector<Choice> choices;
    string text;
    bool ended = false;
    bool step(int answer = -1) {
        if (!script || ended || answer != -1)
            return false;
        while (script->nodes.contains(next)) {
            const auto &n = script->nodes.at(next);
            next = n.next;
            switch (n.op) {
            case 5:
                scene.voice = n.voice;
                text = n.value;
                ++mark.page;
                return true;
            case 10:
            case 11:
                scene.background = n.value;
                width = n.width;
                height = n.height;
                break;
            case 13: {
                if (scene.background.empty())
                    return false;
                constexpr float centers[] = {.5f, .3f, .7f, .1f, .9f, .2f, .8f};
                auto &sprite = scene.sprites[n.slot];
                sprite.file = n.value;
                sprite.x = centers[n.slot] * width;
                sprite.anchorX = .5f;
                sprite.anchorY = 0;
                break;
            }
            case 14:
                scene.remove(n.slot);
                break;
            case 21:
                scene.sprites.clear();
                break;
            default:
                return false;
            }
        }
        ended = true;
        return false;
    }
    bool restore(const Script &book, const string &, const Bookmark &saved) {
        if (!saved.valid(book.nodes.size(), 0))
            return false;
        script = &book;
        next = book.first;
        return saved.replayLinear(*this);
    }
};
struct Runtime : Reader<Machine, Script> {
    Runtime() : Reader("nekosdk") {}
    int onParse(ocha_session env) {
        stop();
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        const string path = ocha_data_dir(env);
        Bytes packedData;
        if (!lower(entry).ends_with(".txt")) {
            if (!lower(entry).ends_with(".pak") || !ocha_valid_path(entry.c_str()))
                return OCHA_API_ERROR;
            ocha::pack::MountedPack pack;
            const string archivePath = path + "/" + entry;
            if (!ocha::pack::mountArchive<ocha::pack::mountNekoSdk>(archivePath.c_str(), pack))
                return ocha_index_only(env, "NEKOPACK4 目录、偏移或记录校验无效");
            Entry script;
            string scriptName;
            size_t total = 0;
            for (const auto &member : pack.entries) {
                if (!ocha_valid_path(member.name.c_str()) || member.size > (32u << 20) ||
                    (total += member.size) > (512u << 20))
                    return ocha_index_only(env, "NEKOPACK4 成员路径或长度无效");
                Entry item{archivePath, u32(member.offset), u32(member.size)};
                auto key = resourceName(member.name);
                if (!arc.files.emplace(key, item).second)
                    return ocha_index_only(env, "NEKOPACK4 资源重名");
                if (!script.size) {
                    array<u8, 19> head{};
                    if (ocha::runtime::readFileAt(archivePath.c_str(), member.offset, head.data(), head.size()) ==
                            int(head.size()) &&
                        !memcmp(head.data(), "NEKOSDK_ADVSCRIPT2", head.size())) {
                        script = item;
                        scriptName = key;
                    }
                }
            }
            if (!script.size)
                return ocha_index_only(env, "NEKOPACK4 缺少 ADVSCRIPT2 场景");
            packedData.resize(script.size);
            if (ocha::runtime::readFileAt(script.path.c_str(), script.offset, packedData.data(), script.size) !=
                int(script.size))
                return ocha_index_only(env, "NEKOPACK4 场景成员读取失败");
            entry = scriptName;
            arc.files.erase(scriptName);
            arc.files.emplace(scriptName, script);
        } else {
            if (!ocha_valid_path(entry.c_str()))
                return OCHA_API_ERROR;
            auto root = entry.substr(0, entry.rfind('/') + 1);
        if (lower(root).ends_with("scr/"))
            root.resize(root.size() - 4);
        for (auto suffix : {".txt", ".bmp", ".wav"}) {
            auto list = ocha_list_files(env, suffix);
            char item[1025];
            while (ocha_next_path(&list, item, sizeof(item)) > 0) {
                if (!ocha_valid_path(item) || !string_view(item).starts_with(root))
                    continue;
                auto full = path + "/" + item;
                auto n = fileSize(full);
                if (string_view(suffix) == ".txt") {
                    if (item != entry && n >= 19) {
                        auto header = Entry{full, 0, 19}.read();
                        if (header.size() == 19 && !memcmp(header.data(), "NEKOSDK_ADVSCRIPT2", 19))
                            return ocha_index_only(env, "暂不支持多个 ADVSCRIPT2 场景");
                    }
                } else if (n && n <= 32u << 20 &&
                           !arc.files
                                .emplace(resourceName(item + root.size()), Entry{full, 0, u32(n)})
                                .second)
                    return ocha_index_only(env, "NekoSDK 资源重名");
            }
        }
        }
        auto full = path + "/" + entry;
        const auto *packedScript = arc.find(entry);
        auto n = !packedData.empty() ? packedData.size() :
                 (packedScript ? packedScript->size : fileSize(full));
        Bytes scriptData = !packedData.empty() ? std::move(packedData) :
                           (packedScript ? packedScript->read() : Entry{full, 0, u32(n)}.read());
        if (!n || n > 32u << 20 || scriptData.empty() || !arc.compile(scriptData))
            return ocha_index_only(env,
                                   arc.error.empty() ? "ADVSCRIPT2 头部无效" : arc.error.c_str());
        Machine check;
        if (!check.restore(arc, entry, Bookmark{1}))
            return ocha_index_only(env, "ADVSCRIPT2 未到达对白");
        while (check.step()) {
        }
        if (!check.ended)
            return ocha_index_only(env, "ADVSCRIPT2 场景不完整");
        return ready(env, "NekoSDK ADVSCRIPT2");
    }
};
} // namespace nekosdk



