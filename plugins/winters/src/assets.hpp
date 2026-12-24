#pragma once
#include "routes.hpp"
#include "movie.hpp"
#include "directory.hpp"
#include "package.hpp"
#include <charconv>

namespace winters {

struct Program : Scripts, Resources {
    struct Film {
        Entry source;
        unsigned frames = 0, ms = 0;
    };
    map<string, Film> movies;
    map<string, Picture> pictures;
    map<string, string> byName;
    map<unsigned, string> byIndex;
    map<string, string> clips;
    map<string, string> movieNames;
    set<string> validated;
    Variables profile;
    map<unsigned, unsigned> gallery;
    vector<unsigned> globals;
    size_t entries = 0;
    u64 checkedBytes = 0;

    Program() {
        decodeImage = [](const Resources &arc, const string &key, Image &out) {
            auto &data = static_cast<const Program &>(arc);
            auto it = data.pictures.find(key);
            return it != data.pictures.end() && it->second.load(out);
        };
    }
    static void insertUnique(auto &table, const auto &key, const string &value) {
        auto [it, ok] = table.emplace(key, value);
        if (!ok)
            it->second.clear();
    }
    static string number(unsigned n) { return (n < 10 ? "0" : "") + to_string(n); }
    void addPicture(Picture item, const string &name, unsigned slot) {
        auto key = to_string(pictures.size());
        pictures.emplace(key, std::move(item));
        if (!name.empty())
            insertUnique(byName, name, key);
        // Both ISD variants reserve graphic ID zero for a cleared layer.
        if (slot)
            insertUnique(byIndex, slot, key);
    }
    bool file(string name, const Entry &data, unsigned slot = 0) {
        auto dot = name.rfind('.');
        if (dot == string::npos)
            return true;
        if (++entries > 200000)
            return fail("资源条目超出上限");
        string stem = name.substr(0, dot), ext = name.substr(dot);
        if (ext == ".png" || ext == ".bmp" || ext == ".jpg" || ext == ".jpeg") {
            addPicture({data, {}}, stem, slot);
        } else if (ext == ".wav" || ext == ".ogg") {
            insertUnique(clips, stem, name);
            files.emplace(name, data);
        } else if (ext == ".mpg" || ext == ".mpeg") {
            insertUnique(movieNames, stem, name);
            movies.emplace(name, Film{data});
        }
        return true;
    }
    bool scripts(const string &path) {
        if (lower(path).ends_with(".ifp")) {
            using namespace ocha::pack;
            MountedPack pack;
            if (!mountArchive<mountWintersIfp>(path.c_str(), pack))
                return fail("SCR.IFP 数据包损坏");
            for (auto &item : pack.entries) {
                if (!item.name.ends_with(".isd"))
                    continue;
                auto slot = indexOf(item.name);
                if (!slot || item.offset > UINT32_MAX || item.size > (16u << 20))
                    return fail("ISD 成员地址或长度无效");
                if (!add(*slot, Entry{path, u32(item.offset), u32(item.size)}.read(16u << 20)))
                    return false;
            }
        } else {
            Directory dir;
            if (!dir.open(path))
                return fail("SCRIPT.DAT 数据包损坏");
            for (auto &item : dir.slots) {
                if (!item.name.ends_with(".isd"))
                    continue;
                if (!add(item.index, item.data.read(16u << 20)))
                    return false;
            }
        }
        if (!link())
            return false;
        if (unit.capybara != lower(path).ends_with(".dat"))
            return fail("包格式与脚本版本不匹配");
        fingerprint = digest;
        return true;
    }
    static optional<unsigned> indexOf(const string &key) {
        if (!key.starts_with("entry_"))
            return nullopt;
        auto first = key.data() + 6, end = key.data() + key.size();
        unsigned id;
        auto r = from_chars(first, end, id);
        if (r.ec != errc() || r.ptr == end || (*r.ptr != '.' && *r.ptr != 'M'))
            return nullopt;
        return id;
    }
    bool art(const string &path) {
        using namespace ocha::pack;
        MountedPack pack;
        if (!mountArchive<mountWintersIfp>(path.c_str(), pack))
            return fail("图像包结构无效");
        if ((entries += pack.entries.size()) > 200000)
            return fail("图像记录过多");
        map<unsigned, Picture> items;
        for (auto &row : pack.entries) {
            auto id = indexOf(row.name);
            if (!id || !(row.name.ends_with(".bmp") || row.name.ends_with(".jpg") ||
                         row.name.ends_with(".png")))
                continue;
            if (row.offset > UINT32_MAX || !row.size || row.size > (32u << 20))
                return fail("图像成员范围无效");
            Entry e{path, u32(row.offset), u32(row.size)};
            if (row.name.ends_with("M.bmp"))
                items[*id].mask = std::move(e);
            else
                items[*id].color = std::move(e);
        }
        for (auto &[id, item] : items) {
            if (!item.color.size)
                return fail("蒙版没有对应图像");
            addPicture(std::move(item), "", id + 1);
        }
        return true;
    }
    bool resources(const string &path, bool cfp) {
        Directory dir;
        if (!dir.open(path, cfp))
            return fail("媒体包结构无效");
        for (auto &item : dir.slots)
            if (!file(item.name, item.data, cfp ? 0 : item.index + 1))
                return false;
        return true;
    }
    bool budget(u64 size) {
        checkedBytes += size;
        return checkedBytes <= 8ull << 30 || fail("读取资源超过上限");
    }
    bool picture(const Unit &u, const Unit::Command &cmd, string &key) {
        if (cmd.named) {
            auto name = lower(u.voices[cmd.a]);
            auto it = byName.find(name);
            if (it == byName.end() || it->second.empty())
                return fail("缺少图像或名称不唯一 " + name);
            key = it->second;
        } else {
            if (!cmd.a)
                return true;
            auto it = byIndex.find(cmd.a);
            if (it == byIndex.end() || it->second.empty())
                return fail("图像编号缺失或冲突 " + to_string(cmd.a));
            key = it->second;
        }
        if (validated.insert("p" + key).second) {
            auto &pic = pictures.at(key);
            Image out;
            if (!budget(u64(pic.color.size) + pic.mask.size) || !pic.load(out))
                return fail("图像或蒙版无法解码");
        }
        return true;
    }
    bool clip(const string &name, string &key) {
        auto it = clips.find(name);
        if (it == clips.end() || it->second.empty())
            return fail("缺少声音或名称不唯一 " + name);
        key = name;
        if (!validated.insert("a" + key).second)
            return true;
        auto &e = files.at(it->second);
        if (!budget(e.size))
            return false;
        auto data = e.read();
        if (!(it->second.ends_with(".ogg") ? oggClip(data) : pcm16(data)))
            return fail("音频格式无效 " + name);
        return true;
    }
    bool video(const Unit::Command &cmd, string &key) {
        auto it = movieNames.find(number(cmd.a));
        if (it == movieNames.end() || it->second.empty())
            return fail("影片编号缺失或冲突 " + to_string(cmd.a));
        key = it->second;
        auto &info = movies.at(key);
        if (!info.frames) {
            Movie film;
            if (!budget(info.source.size) || !film.open(info.source) ||
                !(info.frames = film.measure()))
                return fail("影片或音轨不完整");
            info.ms = unsigned(ceil(info.frames * 1000.0 / film.rate));
        }
        return true;
    }

    bool connect(Unit &u) {
        for (size_t i = 0; i < u.code.size(); ++i) {
            auto &cmd = u.code[i];
            switch (cmd.op) {
            case 0x10:
            case 0x11:
                if (!picture(u, cmd, u.media[i]))
                    return false;
                break;
            case 0x30:
            case 0x31: {
                string name;
                if (cmd.named)
                    name = lower(u.voices[cmd.a]);
                else if (cmd.a)
                    name = string(cmd.op == 0x30 ? "m" : "s") + number(cmd.a);
                auto &key = u.media[i];
                if (!name.empty() && name != "stop" && !clip(name, key))
                    return false;
                break;
            }
            case 0x60:
                if (cmd.b != 65535 && !clip(lower(u.voices[cmd.b]), u.media[i]))
                    return false;
                break;
            case 0x19:
                if (!video(cmd, u.media[i]))
                    return false;
                break;
            }
        }
        return true;
    }
    bool registers() {
        set<unsigned> ids;
        auto collect = [&](const Unit &u) {
            for (auto &cmd : u.code)
                if (cmd.op == 0x250 || cmd.op == 0xa51)
                    ids.insert(cmd.a);
        };
        collect(unit);
        size_t steps = 0;
        for (auto &[id, u] : chapters) {
            collect(u);
            // A replay calls a label with a local replay flag set. Its
            // guarded return bypasses the following persistent unlock.
            Machine vm;
            vm.begin(*this, id);
            while (vm.ticks < unit.code.size() + u.code.size()) {
                if (++steps > 50000000)
                    return fail("回看指令过多");
                auto state = vm.tick();
                if (state != Signal::Continue && state != Signal::Dialogue &&
                    state != Signal::Delay && state != Signal::Input)
                    break;
                if (vm.at.unit != 0 || vm.instruction().op != 0x4f)
                    continue;
                auto at = vm.at.pc;
                auto &code = unit.code;
                if (!at || at + 2 >= code.size() || code[at - 1].op != 0x470 ||
                    !code[at + 1].is(0x7f, code[at - 1].a))
                    break;
                at += 2;
                while (at < code.size() && code[at].op == 0x150)
                    ++at;
                if (at < code.size() && code[at].op == 0x250 && code[at].b == 1)
                    gallery.emplace(id, code[at].a);
                break;
            }
        }
        if (ids.size() > 512)
            return fail("持久变量数量超出上限");
        globals.assign(ids.begin(), ids.end());
        return true;
    }
    bool unlocked(unsigned chapter) const {
        auto item = gallery.find(chapter);
        return item != gallery.end() && Machine::read(profile, item->second) == 1;
    }
    bool prepare() {
        if (!connect(unit))
            return false;
        for (auto &[id, u] : chapters)
            if (!connect(u))
                return false;
        Routes routes;
        return routes.inspect(*this) && registers();
    }
};
} // namespace winters
