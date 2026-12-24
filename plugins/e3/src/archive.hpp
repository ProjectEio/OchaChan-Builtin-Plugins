#pragma once
#include "package.hpp"
#include "runtime/bitmap.hpp"
#include <charconv>
#include <cctype>
#include <span>

namespace e3 {
using namespace std;
using namespace ocha::playback;
using Slice = span<const u8>;

inline bool legal(string_view name) {
    if (name.empty() || name.size() > 512 || name.find_first_of("\\:\n\r\t") != name.npos ||
        name.find('\0') != name.npos || name.find("\xef\xbf\xbd") != name.npos)
        return false;
    for (;;) {
        auto cut = name.find('/');
        auto part = name.substr(0, cut);
        if (part.empty() || part == "." || part == "..")
            return false;
        if (cut == name.npos)
            return true;
        name.remove_prefix(cut + 1);
    }
}
inline string asset(string value) {
    replace(value.begin(), value.end(), '\\', '/');
    if (!legal(value))
        return {};
    return lower(std::move(value));
}
struct Archive : Resources {
    using Bitmap = ocha::runtime::Bitmap;
    string error;
    map<string, pair<u32, u32>> dimensions;
    set<string> tracks;
    bool fail(string reason) {
        if (error.empty())
            error = "E3 " + std::move(reason);
        return false;
    }
    void hash(string_view data) {
        for (auto c : data)
            fingerprint = (fingerprint ^ u8(c)) * 16777619u;
        fingerprint = (fingerprint ^ 255) * 16777619u;
    }
    bool attach(const string &key, Entry file) {
        if (!legal(key) || !file.size || files.size() >= 250000)
            return fail("资源位置或大小无效");
        if (!files.emplace(key, file).second)
            return fail("同一资源有多个来源 " + key);
        hash(key);
        hash(to_string(file.size));
        return true;
    }
    // PackDat3 stores each category in a separate CAB. Script references
    // data/<category>/<member> name one exact directory record.
    bool mount(const string &key, const string &path) {
        if (!key.ends_with(".cab") || !legal(key) || key.find('/') != key.npos)
            return fail("数据包名称无效");
        auto size = fileSize(path);
        if (!size || size > UINT32_MAX)
            return fail("资源包大小无效");
        auto fp = ocha::runtime::openBinary(path.c_str(), "rb");
        if (!fp)
            return fail("无法读取资源包 " + key);
        ocha::pack::MountedPack pack;
        vector<u32> lengths;
        bool ok = ocha::pack::readDirectory(fp, size, pack, &lengths);
        fclose(fp);
        if (!ok)
            return fail("资源包结构不完整 " + key);
        vector<pair<u64, u64>> ranges;
        string dir = "data/" + lower(key.substr(0, key.size() - 4)) + "/";
        for (size_t i = 0; i < pack.entries.size(); ++i) {
            auto &e = pack.entries[i];
            if (e.size != lengths[i])
                return fail("暂不支持不同展开长度的 PackDat3 成员 " + key);
            auto local = asset(utf8(e.name));
            if (local.empty() || !attach(dir + local, Entry{path, u32(e.offset), u32(e.size)}))
                return fail("目录成员无效 " + key);
            ranges.emplace_back(e.offset, e.offset + e.size);
        }
        sort(ranges.begin(), ranges.end());
        for (size_t i = 1; i < ranges.size(); ++i)
            if (ranges[i].first < ranges[i - 1].second)
                return fail("资源数据范围重叠 " + key);
        return true;
    }
    static bool bitmap(const Bytes &b, Bitmap &out) {
        size_t budget = 8u << 20;
        if (b.size() < 45 || memcmp(b.data(), "\x89PNG\r\n\x1a\n", 8) ||
            memcmp(b.data() + b.size() - 8, "IEND", 4))
            return false;
        return out.decode(b, budget);
    }
    bool image(const string &key) {
        if (dimensions.contains(key))
            return true;
        if (!key.ends_with(".png") || !files.contains(key))
            return fail("缺少 PNG 图层 " + key);
        Bitmap out;
        if (!bitmap(read(key, 16u << 20), out))
            return fail("PNG 图层损坏 " + key);
        dimensions[key] = {u32(out.w), u32(out.h)};
        return true;
    }
    static bool wav(Slice b) {
        if (b.size() < 44 || memcmp(b.data(), "RIFF", 4) || le(b.data() + 4) != b.size() - 8 ||
            memcmp(b.data() + 8, "WAVE", 4))
            return false;
        unsigned align = 0;
        bool audio = false;
        for (size_t at = 12; at < b.size();) {
            if (at + 8 > b.size())
                return false;
            auto p = b.data() + at;
            unsigned n = le(p + 4);
            if (n > b.size() - at - 8)
                return false;
            if (!memcmp(p, "fmt ", 4)) {
                if (align || n < 16 || le16(p + 8) != 1 || le16(p + 22) != 16)
                    return false;
                unsigned rate = le(p + 12);
                align = le16(p + 10) * 2;
                if ((align != 2 && align != 4) || rate < 8000 || rate > 192000 ||
                    le16(p + 20) != align || le(p + 16) != rate * align)
                    return false;
            } else if (!memcmp(p, "data", 4)) {
                if (!align || !n || n % align || audio)
                    return false;
                audio = true;
            }
            at += 8 + n + (n & 1);
            if (at > b.size())
                return false;
        }
        return audio;
    }
    static bool vorbis(Slice b) {
        bool eof = false;
        u32 stream = 0, sequence = 0;
        for (size_t pos = 0; pos < b.size();) {
            if (eof || b.size() - pos < 27)
                return false;
            auto h = b.data() + pos;
            if (memcmp(h, "OggS", 4) || h[4] || (h[5] & ~7) || le(h + 18) != sequence++)
                return false;
            size_t prefix = 27 + h[26];
            if (b.size() - pos < prefix)
                return false;
            size_t n = 0;
            for (size_t i = 27; i < prefix; ++i)
                n += h[i];
            if (n > b.size() - pos - prefix)
                return false;
            if (!pos) {
                stream = le(h + 14);
                auto id = h + prefix;
                if (n < 30 || !(h[5] & 2) || memcmp(id, "\x01vorbis", 7) || le(id + 7) || !id[11] ||
                    id[11] > 2 || le(id + 12) < 8000 || le(id + 12) > 192000)
                    return false;
            } else if (stream != le(h + 14) || (h[5] & 2))
                return false;
            eof = h[5] & 4;
            pos += prefix + n;
        }
        return eof && sequence > 1;
    }
    bool audio(const string &key) {
        if (tracks.contains(key))
            return true;
        if (!files.contains(key))
            return fail("缺少声音资源 " + key);
        auto b = read(key);
        if (key.ends_with(".wav") ? !wav(b) : (!key.ends_with(".ogg") || !vorbis(b)))
            return fail("音频结构或编码无效 " + key);
        tracks.insert(key);
        return true;
    }
};
} // namespace e3
