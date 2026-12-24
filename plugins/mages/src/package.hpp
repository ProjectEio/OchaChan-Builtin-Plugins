#pragma once
#include "runtime/resources.hpp"

namespace ocha::mages {
using namespace playback;

struct Package : Resources {
    map<u32, string> scripts;
    map<u32, string> cast, voices, music;
    map<string, string> movies;
    string error;

    // Background sizes belong to the MPK members. Wide pans and tall
    // scrolls must not be squeezed into one screen. Cache the PNG IHDR on
    // first use, including during the deterministic bookmark replay.
    mutable map<u32,pair<int,int>> dimensions;
    pair<int,int> plateSize(u32 id) const {
        if (auto it=dimensions.find(id); it!=dimensions.end()) return it->second;
        auto *f=find("bg/"+to_string(id));
        u8 header[24]{};
        int w=1920, h=1080;
        if (f && f->size>=sizeof header &&
            runtime::readFileAt(f->path.c_str(),f->offset,header,sizeof header)==sizeof header &&
            !memcmp(header,"\x89PNG\r\n\x1a\n",8) && !memcmp(header+12,"IHDR",4)) {
            auto read32=[](const u8 *p) {return u32(p[0])<<24|u32(p[1])<<16|u32(p[2])<<8|p[3];};
            u32 x=read32(header+16),y=read32(header+20);
            if (x && y && x<=4096 && y<=4096 && u64(x)*y<=12*1024*1024) {
                w=int(x); h=int(y);
            }
        }
        return dimensions.emplace(id,pair{w,h}).first->second;
    }

    // MPK v2 stores three 64-bit fields. Entry uses 32-bit ranges, so reject
    // unrepresentable records instead of narrowing a high offset into the TOC.
    bool mount(const string &path, const string &kind) {
        const u64 length = fileSize(path);
        u8 header[64];
        if (runtime::readFileAt(path.c_str(), 0, header, sizeof header) != sizeof header ||
            memcmp(header, "MPK\0\0\0\2\0", 8))
            return false;
        const u32 count = le(header + 8);
        if (!count || count > 32768 || files.size() + count > 65536 || 64 + count * 256 > length)
            return false;
        Bytes table(count * 256);
        if (runtime::readFileAt(path.c_str(), 64, table.data(), table.size()) != int(table.size()))
            return false;
        // Optional visual assets do not change the script bookmarks.
        if (kind != "manual" && kind != "mask")
            fingerprint = (fingerprint ^ runtime::fnv1a(table.data(), table.size())) * 16777619u;
        for (u32 i = 0; i < count; ++i) {
            const auto p = table.data() + i * 256;
            const auto end = std::find(p + 32, p + 256, 0);
            u32 id = le(p + 4), offset = le(p + 8), size = le(p + 16);
            if (le(p) || le(p + 12) || le(p + 20) || le(p + 28) || le(p + 24) != size ||
                offset < 64 + table.size() || !size || size > (32u << 20) ||
                u64(offset) + size > length || end == p + 32 || end == p + 256 || id >= count)
                return false;
            string name = lower(string(reinterpret_cast<const char *>(p + 32), end - p - 32));
            string key = kind + "/" + to_string(id);
            if (kind == "script") {
                if (!name.ends_with(".scx") || !scripts.emplace(id, name).second)
                    return false;
            } else if (kind == "manual") {
                if (id > 1 || name != "page" + to_string(id + 1) + ".png")
                    return false;
            } else if (kind == "mask") {
                if (!name.ends_with(".png"))
                    return false;
            } else if (kind == "system") {
                if (name != "font.png" && name != "wavtable.dat" && !name.ends_with(".dds"))
                    continue;
                key = name;
            } else if (kind == "bg" || kind == "chara") {
                if (!name.ends_with(kind == "chara" && (id & 1) ? ".lay" : ".png"))
                    return false;
                if (kind == "chara" && !(id & 1))
                    cast[id] = name.substr(0, name.find('_'));
            } else {
                if (!name.ends_with(".ogg"))
                    return false;
                if (kind == "voice")
                    voices[id] = name.substr(0, name.find('_'));
                if (kind == "bgm")
                    music[id] = name.substr(0, name.size() - 4);
                key += ".ogg";
            }
            if (!files.emplace(key, Entry{path, offset, size}).second)
                return false;
        }
        return true;
    }

    bool open(ocha_session h, const string &entry) {
        auto list = ocha_list_files(h, ".mpk");
        const auto folder = lower(entry.substr(0, entry.rfind('/') + 1));
        map<string, string> packs;
        char file[1025];
        while (ocha_next_path(&list, file, sizeof file) > 0) {
            string rel = file;
            auto at = rel.rfind('/') + 1;
            if (lower(rel.substr(0, at)) != folder || !ocha_valid_path(file))
                continue;
            if (!packs.emplace(lower(rel.substr(at)), rel).second) {
                error = "同目录存在同名 MPK 文件 " + rel;
                return false;
            }
        }
        auto videos = ocha_list_files(h, ".bk2");
        while (ocha_next_path(&videos, file, sizeof file) > 0) {
            if (!ocha_valid_path(file))
                continue;
            string rel = lower(file);
            auto at = rel.rfind('/') + 1;
            auto dir = rel.substr(0, at);
            if (dir != folder + "movie/1280x720/" && dir != folder + "movie/1920x1080/")
                continue;
            auto name = rel.substr(at);
            if (!movies.contains(name) || dir.ends_with("1280x720/"))
                movies[name] = string(ocha_data_dir(h)) + "/" + file;
        }
        for (string id : {"script", "system", "bg", "chara", "voice", "bgm", "se", "manual", "mask"}) {
            auto item = packs.find(id + ".mpk");
            if (item == packs.end()) {
                if (id == "voice" || id == "bgm" || id == "se" || id == "manual" || id == "mask")
                    continue;
                error = "缺少同目录的 " + id + ".mpk";
                return false;
            }
            if (!mount(string(ocha_data_dir(h)) + "/" + item->second, id)) {
                error = "不支持的 MPK 版本或目录损坏 " + item->second;
                return false;
            }
        }
        return true;
    }
};
} // namespace ocha::mages
