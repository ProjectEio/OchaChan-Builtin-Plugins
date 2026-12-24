#pragma once
#include "media.hpp"
namespace kscript {
struct Archive : Resources {
    Script script;
    map<string, Art> images;
    map<string, Mask> masks;
    map<string, Animation> animations;
    set<string> sounds;
    string error;
    void hash(BytesView bytes) {
        for (auto c : bytes)
            fingerprint = (fingerprint ^ c) * 16777619u;
        fingerprint = (fingerprint ^ 0xff) * 16777619u;
    }
    bool fail(string message) {
        if (error.empty())
            error = "KScript " + std::move(message);
        return false;
    }
    bool mount(const string &path) {
        using namespace ocha::pack;
        MountedPack pack;
        if (!mountArchive<mountKscript>(path.c_str(), pack))
            return fail("资源包结构不完整或版本不支持");
        vector<pair<u64, u64>> ranges;
        for (auto &f : pack.entries) {
            auto name = lower(utf8(f.name));
            if (!identifier(name) || name.find("\xef\xbf\xbd") != name.npos || !f.size ||
                f.size > UINT32_MAX || f.offset > UINT32_MAX ||
                !files.emplace(name, Entry{path, u32(f.offset), u32(f.size)}).second ||
                files.size() > 200000)
                return fail("KPC 成员重复、过多或为空");
            ranges.emplace_back(f.offset, f.offset + f.size);
            hash({reinterpret_cast<const u8 *>(name.data()), name.size()});
            fingerprint = (fingerprint ^ u32(f.size)) * 16777619u;
        }
        sort(ranges.begin(), ranges.end());
        for (size_t i = 1; i < ranges.size(); ++i)
            if (ranges[i].first < ranges[i - 1].second)
                return fail("KPC 成员重叠");
        return true;
    }
    bool loadScript() {
        if (!files.contains("script.snr"))
            return fail("缺少 script.snr");
        auto b = read("script.snr");
        if (!script.parse(b)) {
            error = script.error;
            return false;
        }
        hash(b);
        return true;
    }
    bool image(const string &name) {
        if (images.contains(name))
            return true;
        if (!files.contains(name) || !name.ends_with(".kgp"))
            return fail("缺少 KGP 图片 " + name);
        Bitmap bitmap;
        Art a;
        if (!a.parse(read(name, 20u << 20), bitmap))
            return fail("GRPH 包头、图片或帧表无效 " + name);
        images.emplace(name, std::move(a));
        return true;
    }
    bool mask(const string &name) {
        if (masks.contains(name))
            return true;
        if (!files.contains(name) || !name.ends_with(".ksl"))
            return fail("缺少 KSL 区域图 " + name);
        Mask m;
        auto b = read(name);
        if (!m.parse(b))
            return fail("KSLM 区域图损坏 " + name);
        size_t total = m.pixels.size();
        for (auto &[key, map] : masks)
            total += map.pixels.size();
        if (total > 64u << 20)
            return fail("KSLM 区域图使用内存过多");
        masks.emplace(name, std::move(m));
        return true;
    }
    bool animation(const string &name) {
        if (animations.contains(name))
            return true;
        if (!files.contains(name) || !name.ends_with(".ksa"))
            return fail("缺少 KSA 动作 " + name);
        Animation a;
        auto b = read(name);
        if (!a.parse(b))
            return fail("KSAW 动作格式无效 " + name);
        for (auto &step : a.sequence)
            if (!image(step.image))
                return false;
        animations.emplace(name, std::move(a));
        return true;
    }
    bool sound(const string &name) {
        if (sounds.contains(name))
            return true;
        if (!files.contains(name) || !name.ends_with(".ogg"))
            return fail("缺少 Ogg 音频 " + name);
        auto b = read(name);
        unsigned stream = 0, seq = 0;
        bool ended = false;
        for (size_t pos = 0; pos < b.size();) {
            auto p = b.data() + pos;
            if (ended || b.size() - pos < 27 || memcmp(p, "OggS", 4) || p[4] || le(p + 18) != seq++)
                return fail("Ogg 页头错误 " + name);
            size_t head = 27 + p[26];
            if (b.size() - pos < head)
                return fail("Ogg 分段表缺失 " + name);
            size_t n = 0;
            for (size_t j = 27; j < head; ++j)
                n += p[j];
            if (b.size() - pos - head < n)
                return fail("Ogg 数据不完整 " + name);
            if (!pos) {
                stream = le(p + 14);
                auto id = p + head;
                if (!(p[5] & 2) || n < 30 || memcmp(id, "\x01vorbis", 7) || le(id + 7) || !id[11] ||
                    id[11] > 2 || le(id + 12) < 8000 || le(id + 12) > 192000)
                    return fail("Vorbis 音轨不支持 " + name);
            } else if (stream != le(p + 14) || (p[5] & 2))
                return fail("音频流编号错误 " + name);
            ended = p[5] & 4;
            pos += head + n;
        }
        if (!ended || seq < 2)
            return fail("Ogg 缺少末页 " + name);
        sounds.insert(name);
        return true;
    }
};
} // namespace kscript
