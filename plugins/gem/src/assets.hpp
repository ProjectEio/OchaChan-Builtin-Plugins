#pragma once
#include "settings.hpp"
#include "runtime/scene_state.hpp"
#include "runtime/image.hpp"
#include "runtime/sound.hpp"
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 8192
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-parameter"
#endif
#include "../../../third_party/stb/stb_image.h"
#ifdef __clang__
#pragma clang diagnostic pop
#endif
namespace gem {

struct Game : Story, Settings, Resources {
    set<string> verifiedImages;
    map<string, double> verifiedSounds;
    map<string, int> movieTime;
    u64 readBytes = 0;
    void digest(string_view s) {
        for (unsigned char c : s)
            fingerprint = (fingerprint ^ c) * 16777619u;
    }
    static bool decode(const Resources &assets, const string &name, Image &pic) {
        auto bytes = assets.read(name);
        int w = 0, h = 0, components = 0;
        if (bytes.empty() ||
            !stbi_info_from_memory(bytes.data(), int(bytes.size()), &w, &h, &components) ||
            w <= 0 || h <= 0 || u64(w) * h > 8u << 20)
            return false;
        auto data = stbi_load_from_memory(bytes.data(), int(bytes.size()), &w, &h, &components, 4);
        if (!data)
            return false;
        pic.w = w;
        pic.h = h;
        pic.rgba.resize(size_t(w) * h);
        memcpy(pic.rgba.data(), data, pic.rgba.size() * 4);
        stbi_image_free(data);
        return true;
    }
    bool database(const string &path, bool config) {
        auto n = fileSize(path);
        if (!n || n > 96u << 20)
            return fail("GEM 数据库不存在或过大");
        Database db;
        if (!db.open(Entry{path, 0, u32(n)}.read(96u << 20)))
            return fail(db.error);
        digest({reinterpret_cast<const char *>(db.bytes.data()), db.bytes.size()});
        decodeImage = decode;
        if (config)
            return loadSettings(db) || fail(db.error);
        return loadStory(db);
    }
    bool add(string relative, const string &full) {
        auto key = resourceName(relative);
        u64 n = fileSize(full);
        if (!n || n > 256u << 20 || files.size() > 200000 ||
            !files.emplace(key, Entry{full, 0, u32(n)}).second)
            return fail("GEM 原始数据文件重复或尺寸无效");
        return true;
    }
    string resolve(string folder, string name, initializer_list<const char *> extensions) const {
        auto path = resourceName(folder.empty() ? name : folder + "/" + name);
        if (path.empty() || path[0] == '/' || path.find(':') != path.npos ||
            path.find("../") != path.npos)
            return {};
        for(auto ext:extensions)
            if(path.ends_with(ext))return files.contains(path)?path:string{};
        string match;
        for (auto ext : extensions) {
            auto full = path + ext;
            if (!files.contains(full))
                continue;
            if (!match.empty())
                return {};
            match = full;
        }
        return match;
    }
    bool picture(const string &name, string &file) {
        file = resolve("cg", name, {".png", ".bmp", ".jpg", ".jpeg"});
        if (file.empty())
            return fail("GEM 缺少图像或同名图像不唯一 " + name);
        if (verifiedImages.contains(file))
            return true;
        Image image;
        if ((readBytes += files.at(file).size) > 4ull << 30 || !decode(*this, file, image))
            return fail("GEM 图像无法读取 " + file);
        verifiedImages.insert(file);
        return true;
    }
    static double duration(const Bytes &b) {
        auto p = b.data();
        if (b.size() >= 44 && !memcmp(p, "RIFF", 4) && !memcmp(p + 8, "WAVE", 4)) {
            if (le(p + 4) > b.size() - 8)
                return 0;
            unsigned rate = 0, stride = 0;
            for (size_t i = 12; i + 8 <= b.size();) {
                auto n = le(p + i + 4);
                if (n > b.size() - i - 8)
                    return 0;
                if (!memcmp(p + i, "fmt ", 4)) {
                    if (n < 16 || le16(p + i + 8) != 1 || le16(p + i + 22) != 16)
                        return 0;
                    auto ch = le16(p + i + 10);
                    rate = le(p + i + 12);
                    stride = 2 * ch;
                    if (ch < 1 || ch > 2 || rate < 8000 || rate > 192000 ||
                        le16(p + i + 20) != stride)
                        return 0;
                }
                if (!memcmp(p + i, "data", 4))
                    return rate && n % stride == 0 ? n * 1000. / (rate * stride) : 0.;
                i += 8 + n + (n & 1u);
            }
        }
        if (b.size() < 64 || memcmp(p, "OggS", 4))
            return 0;
        size_t i = 0;
        u64 granule = 0;
        u32 rate = 0;
        bool last = false;
        while (i < b.size()) {
            auto page = p + i;
            if (last || b.size() - i < 27 || memcmp(page, "OggS", 4) || page[4])
                return 0;
            unsigned count = page[26];
            size_t head = 27 + count;
            if (head > b.size() - i)
                return 0;
            size_t n = 0;
            for (unsigned k = 0; k < count; ++k)
                n += page[27 + k];
            if (n > b.size() - i - head)
                return 0;
            if (!i) {
                auto id = page + head;
                if (n < 30 || memcmp(id, "\x01vorbis", 7) || !id[11] || id[11] > 2)
                    return 0;
                rate = le(id + 12);
                if (rate < 8000 || rate > 192000)
                    return 0;
            }
            last = page[5] & 4;
            granule = (u64(le(page + 10)) << 32) | le(page + 6);
            i += head + n;
        }
        return last && granule < rate * 3600ull ? granule * 1000. / rate : 0;
    }
    bool sound(const string &name, int mode, string &stem) {
        auto folder = channels.find(mode);
        if (folder == channels.end())
            return fail("GEM 声音通道没有定义");
        auto path = resolve(folder->second, name, {".wav", ".ogg"});
        if (path.empty())
            return fail("GEM 缺少声音或同名声音不唯一 " + name);
        stem = path.substr(0, path.size() - 4);
        if (verifiedSounds.contains(stem))
            return true;
        if ((readBytes += files.at(path).size) > 4ull << 30)
            return fail("GEM 资源过大");
        auto bytes = files.at(path).read();
        size_t size = bytes.size();
        if (size < 4 || memcmp(bytes.data(), path.ends_with(".wav") ? "RIFF" : "OggS", 4))
            return fail("GEM 声音格式错误 " + name);
        double ms = duration(bytes);
        if (!(ms > 0))
            return fail("GEM 声音无法解码 " + name);
        verifiedSounds.emplace(stem, ms);
        return true;
    }
};
} // namespace gem
