#pragma once
#include "library.hpp"
#include "clips.hpp"
#include "names.hpp"
#include "runtime/scene_state.hpp"
namespace lambda_cls {
struct Archive : Resources {
    map<string, Entry> members;
    // A pack may contain distinct media records with the exact same
    // identifier. Keep their record order. A bare name cannot select one.
    map<string, vector<Entry>> variants;
    size_t recordCount = 0;
    vector<string> catalogs;
    AssetNames dictionary;
    AssetNames::Table musicFiles;
    map<string, string> external;
    void addAudioPath(string relative, const string &path) {
        auto [it, added] = external.emplace(lower(std::move(relative)), path);
        if (!added && it->second != path)
            it->second.clear();
    }
    map<string, vector<Frame>> pictures;
    map<unsigned, Section> opening;
    vector<string> introduction;
    set<string> assets;
    string error;
    bool fail(string s) {
        if (error.empty())
            error = std::move(s);
        return false;
    }
    void hash(string_view data) {
        for (unsigned char c : data)
            fingerprint = (fingerprint ^ c) * 16777619u;
        fingerprint = (fingerprint ^ 0xff) * 16777619u;
    }
    static bool manifest(const string &path, vector<string> &paths) {
        auto n = fileSize(path);
        if (!n || n > 65536)
            return false;
        auto b = Entry{path, 0, u32(n)}.read();
        if (b.empty())
            return false;
        string list = utf8(string_view(reinterpret_cast<const char *>(b.data()), b.size()));
        string_view rest = list;
        set<string> names;
        while (!rest.empty()) {
            auto len = rest.find('\n');
            auto name = rest.substr(0, len);
            rest.remove_prefix(len == rest.npos ? rest.size() : len + 1);
            if (name.ends_with('\r'))
                name.remove_suffix(1);
            if (name.empty())
                continue;
            auto key = lower(string(name));
            if (!keyName(key) || key.find('\0') != key.npos ||
                key.find("\xef\xbf\xbd") != key.npos || !key.ends_with(".dat") ||
                !names.insert(key).second || paths.size() >= 256)
                return false;
            paths.push_back(key);
        }
        return !paths.empty();
    }
    bool mount(const string &path) {
        using namespace ocha::pack;
        MountedPack pack;
        if (!mountArchive<mountLambdaCls>(path.c_str(), pack))
            return fail("Lambda 资源包结构不完整或版本不支持");
        if ((recordCount += pack.entries.size()) > 200000)
            return fail("Lambda 资源过多");
        map<string, string> names;
        vector<pair<u64, u64>> ranges;
        auto media = [](const Entry &src) {
            char h[12];
            if (src.size < 32 ||
                ocha::runtime::readFileAt(src.path.c_str(), src.offset, h, 12) != 12)
                return 0;
            if (!memcmp(h, "CLS_TEXFILE", 12))
                return 1;
            if (!memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4))
                return 2;
            if (!memcmp(h, "OggS", 4))
                return 3;
            return 0;
        };
        for (auto &item : pack.entries) {
            auto key = lower(utf8(item.name));
            if (!keyName(key) || key.find("\xef\xbf\xbd") != key.npos || item.offset < 32 ||
                item.offset > UINT32_MAX || !item.size || item.size > UINT32_MAX)
                return fail("Lambda 文件名或成员范围无效");
            ranges.emplace_back(item.offset, item.offset + item.size);
            // A later file in BOOT.DAT is a publisher update of earlier members.
            auto [it, inserted] = names.emplace(key, item.name);
            Entry entry{path, u32(item.offset), u32(item.size)};
            if (inserted) {
                members.insert_or_assign(key, entry);
                variants.erase(key);
            } else {
                auto kind = media(entry);
                if (it->second != item.name || !kind)
                    return fail("Lambda 文件名重复 " + key);
                auto &set = variants[key];
                if (set.empty()) {
                    set.push_back(members.at(key));
                    members.erase(key);
                }
                if (media(set.front()) != kind)
                    return fail("Lambda 同名资源类型不一致 " + key);
                set.push_back(entry);
            }
            hash(key);
            hash(to_string(item.size));
        }
        sort(ranges.begin(), ranges.end());
        for (size_t i = 1; i < ranges.size(); ++i)
            if (ranges[i].first < ranges[i - 1].second)
                return fail("Lambda 文件数据重叠");
        return true;
    }

    bool lookup(MediaKind kind, const string &name, string &result) {
        const auto &table = dictionary[kind];
        auto key = lower(name);
        string symbol = key;
        if (auto it = table.find(key); it != table.end()) {
            if (it->second.empty())
                return fail("Lambda 资源别名不唯一 " + name);
            symbol = it->second;
        }
        result = symbol;
        if (kind == MediaKind::Music) {
            if (auto found = musicFiles.find(symbol); found != musicFiles.end()) {
                if (found->second.empty() ||
                    (found->second != symbol &&
                     (members.contains(symbol) || variants.contains(symbol))))
                    return fail("Lambda 乐曲标识不唯一 " + symbol);
                result = found->second;
            }
        }
        if (result != key && (members.contains(key) || variants.contains(key)))
            return fail("Lambda 资源名称冲突 " + name);
        return true;
    }
    bool link(MediaKind kind, const string &name, string &result) {
        if (!lookup(kind, name, result))
            return false;
        if (result != lower(name)) {
            hash(name);
            hash(result);
        }
        return bind(result, kind == MediaKind::Picture);
    }

    bool bind(const string &key, bool visual) {
        if (variants.contains(key))
            return fail("Lambda 同名资源需要目录序号 " + key);
        auto it = members.find(key);
        if (it == members.end())
            return fail("Lambda 缺少原始资源 " + key);
        if (assets.contains(key))
            return visual == pictures.contains(key) || fail("Lambda 同一资源被用作不同类型 " + key);
        auto b = it->second.read(64u << 20);
        if (visual) {
            vector<Frame> info;
            Image pic;
            if (!frames(b, info))
                return fail("Lambda TEXFILE 头损坏 " + key);
            for (auto &f : info)
                if (!decode(b, f, pic))
                    return fail("Lambda TEXFILE 像素数据损坏 " + key);
            pictures.emplace(key, std::move(info));
            files.emplace(key, it->second);
        } else {
            auto source = it->second;
            string reference;
            if (b.size() >= 12 && !memcmp(b.data(), "CLS_FILENAME", 12)) {
                if (!fileReference(b, reference))
                    return fail("Lambda 音频路径表无效 " + key);
                auto pos = external.find(reference);
                if (pos == external.end() || pos->second.empty())
                    return fail("Lambda 外部音频缺失或不唯一 " + reference);
                auto size = fileSize(pos->second);
                if (!size || size > 32u << 20)
                    return fail("Lambda 外部音频长度无效 " + reference);
                source = Entry{pos->second, 0, u32(size)};
                b = source.read();
                hash(reference);
                hash(to_string(size));
            }
            if (b.size() > 32u << 20)
                return fail("Lambda 音频过大 " + key);
            bool pcm = b.size() >= 4 && !memcmp(b.data(), "RIFF", 4);
            const char *ext = pcm ? ".wav" : ".ogg";
            if (pcm)
                source.size = waveExtent(b, reference.empty());
            if ((!reference.empty() && !reference.ends_with(ext)) ||
                !(pcm ? source.size != 0 : vorbisStream(b)))
                return fail("Lambda 音频结构无效 " + key);
            if (!files.emplace(key + ext, std::move(source)).second)
                return fail("Lambda 音频名称冲突 " + key);
        }
        assets.insert(key);
        return true;
    }
    bool load() {
        MessageLibrary library;
        u64 total = 0;
        decodeImage = [](const Resources &arc, const string &key, Image &image) {
            auto &self = static_cast<const Archive &>(arc);
            auto it = self.pictures.find(key);
            return it != self.pictures.end() &&
                   decode(self.members.at(key).read(64u << 20), it->second.back(), image);
        };
        for (auto &[key, src] : members) {
            u8 head[4];
            if (src.size < 4 ||
                ocha::runtime::readFileAt(src.path.c_str(), src.offset, head, 4) != 4)
                continue;
            if (!memcmp(head, "CLS_", 4) && src.size <= 65536) {
                char t[8];
                if (src.size >= 12 &&
                    ocha::runtime::readFileAt(src.path.c_str(), src.offset + 4, t, 8) == 8 &&
                    !memcmp(t, "FILENAME", 8)) {
                    if ((total += src.size) > (128u << 20))
                        return fail("Lambda 音乐索引过大");
                    string relative, symbol;
                    if (fileReference(src.read(), relative, &symbol))
                        AssetNames::add(musicFiles, symbol, key);
                }
                continue;
            }
            bool binary = !memcmp(head, "CLS\0", 4);
            if (!binary && memcmp(head, "MBT0", 4))
                continue;
            if ((total += src.size) > (128u << 20))
                return fail("Lambda 剧本超过容量上限");
            auto b = src.read(16u << 20);
            if (b.empty())
                return fail("Lambda 剧本无法读取");
            hash(string_view(reinterpret_cast<const char *>(b.data()), b.size()));
            if (binary) {
                Unit item;
                if (!item.parse(b))
                    return fail("Lambda CLS 入口、操作数或文本不完整 " + key);
                // The opening entries are numbered by their internal label, not
                // by archive order or the compiler's source file path.
                for (auto &[name, section] : item.sections) {
                    if (!name.starts_with("open"))
                        continue;
                    unsigned index = 1;
                    if (name.size() > 4) {
                        auto end = name.data() + name.size();
                        auto parsed = from_chars(name.data() + 4, end, index);
                        if (parsed.ec != errc() || parsed.ptr != end)
                            continue;
                    }
                    if (!index || index > 256 || !opening.emplace(index, std::move(section)).second)
                        return fail("Lambda 开场编号无效或重复");
                }
            } else {
                Messages book;
                if (!book.parse(b))
                    return fail("Lambda MBT0 消息表无效 " + key);
                if (!library.add(std::move(book)))
                    return fail(library.error);
            }
        }
        if (!library.opening(introduction))
            return fail(library.error);
        if (opening.empty() == introduction.empty())
            return fail("Lambda 需要唯一的开场脚本或 #TYPE_OP 消息组");
        if (!introduction.empty()) {
            u64 bytes = 0;
            for (auto &program : catalogs) {
                auto size = fileSize(program);
                if (size > (32u << 20))
                    continue;
                if ((bytes += size) > (128u << 20))
                    return fail("Lambda 资源名称表过大");
                AssetNames names;
                if (!names.read(program))
                    continue;
                if (dictionary.rows && dictionary.aliases != names.aliases)
                    return fail("Lambda 当前目录有不同的资源名称表");
                dictionary = std::move(names);
            }
        }
        if (!opening.empty()) {
            if (opening.rbegin()->first != opening.size())
                return fail("Lambda 开场脚本编号不连续");
            for (auto &[number, section] : opening)
                for (auto &c : section) {
                    if (c.op == Op::Background || c.op == Op::Actor) {
                        if (!bind(c.value, true))
                            return false;
                    } else if (c.op == Op::Music || c.op == Op::Voice) {
                        if (!bind(c.value, false))
                            return false;
                    }
                }
        }
        return true;
    }
};
} // namespace lambda_cls
