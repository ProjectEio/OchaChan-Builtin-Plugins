#pragma once
#include "scw5.hpp"
#include "movie.hpp"
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 8192
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#pragma clang diagnostic ignored "-Wunused-parameter"
#endif
#include "../../../third_party/stb/stb_image.h"
#ifdef __clang__
#pragma clang diagnostic pop
#endif

namespace cherry {
struct Script : Resources {
    map<string, Module> modules;
    string entry;
    mutable string issue;
    mutable Vorbis decoder;
    mutable map<string, pair<int, int>> pictures;
    mutable set<string> sounds;
    mutable map<string, u32> films;
    size_t scriptBytes = 0, statements = 0;
    static bool decode(const Resources &assets, const string &key, Image &out) {
        auto bytes = assets.read(key);
        if (key.ends_with(".bmp"))
            return loadBitmap(bytes, out);
        if (bytes.empty())
            return false;
        int w = 0, h = 0, n = 0;
        if (!stbi_info_from_memory(bytes.data(), int(bytes.size()), &w, &h, &n) || w <= 0 ||
            h <= 0 || u64(w) * h > 8u << 20)
            return false;
        auto p = stbi_load_from_memory(bytes.data(), int(bytes.size()), &w, &h, &n, 4);
        if (!p)
            return false;
        out.w = w;
        out.h = h;
        out.rgba.resize(size_t(w) * h);
        memcpy(out.rgba.data(), p, out.rgba.size() * 4);
        stbi_image_free(p);
        for (auto &pixel : out.rgba) {
            u32 alpha = pixel >> 24;
            if (alpha == 255)
                continue;
            auto src = pixel;
            pixel = alpha << 24;
            for (unsigned k = 0; k < 24; k += 8)
                pixel |= (((src >> k) & 255) * alpha / 255) << k;
        }
        return true;
    }
    bool fail(const string &reason) const {
        if (issue.empty())
            issue = reason;
        return false;
    }
    static string name(string file) {
        file = resourceName(std::move(file));
        if (!file.ends_with(".scw"))
            file += ".scw";
        return file;
    }
    bool add(const string &file, const Bytes &input) {
        if (input.empty() || modules.size() >= 8192 || (scriptBytes += input.size()) > 96u << 20)
            return fail("缺少脚本或脚本超限 " + file);
        Module module;
        if (input.size() >= 15 && !memcmp(input.data(), "SCW for GsWin3\0", 15)) {
            Directory3 index;
            if (!index.index(input, module))
                return fail("GsWin 3 目录或控制流无效 " + file);
            if (module.configuration)
                return true;
            if (!index.bind(input, module))
                return fail(file + " " + module.issue);
        } else if (!Directory5::parse(input, module))
            return fail(file + " " + (module.issue.empty() ? "GsWin 5 记录无效" : module.issue));
        if ((statements += module.code.size()) > 1500000)
            return fail("脚本指令过多");
        auto key = name(file);
        if (!modules.emplace(key, std::move(module)).second)
            return fail("重名脚本 " + key);
        for (unsigned char c : key)
            fingerprint = (fingerprint ^ c) * 16777619u;
        fingerprint =
            ocha::runtime::fnv1a(input.data(), u32(input.size())) ^ (fingerprint * 16777619u);
        return true;
    }
    bool link() {
        if (modules.empty())
            return fail("没有可执行的 SCW 脚本");
        decodeImage = decode;
        if (modules.size() == 1)
            entry = modules.begin()->first;
        else if (modules.contains("start.scw"))
            entry = "start.scw";
        else
            return fail("多脚本目录缺少 START.SCW");
        auto version = modules.at(entry).version;
        for (auto &[key, unit] : modules) {
            if (unit.version != version)
                return fail("目录内 SCW 版本不一致 " + key);
            if (version == 5)
                for (auto &t : unit.code)
                    if (t.op == 0x1ce)
                        for (size_t i = 1; i < t.args.size(); i += 2) {
                            auto target = name(unit.strings.at(t.args[i].data));
                            if (!modules.contains(target))
                                return fail("未定义选项脚本 " + target);
                        }
        }
        return true;
    }
    bool parse(const Bytes &bytes) { return add("start.scw", bytes) && link(); }
    bool resolve(string &key, initializer_list<const char *> suffixes) const {
        key = resourceName(key);
        if (key.empty() || key.size() > 255)
            return false;
        for (auto suffix : suffixes)
            if (key.ends_with(suffix))
                return find(key) != nullptr;
        string match;
        for (auto suffix : suffixes)
            if (find(key + suffix)) {
                if (!match.empty())
                    return fail("媒体重名 " + key);
                match = key + suffix;
            }
        if (match.empty())
            return false;
        key = std::move(match);
        return true;
    }
    bool graphic(string &key) const {
        if (!resolve(key, {".bmp", ".png", ".jpg", ".jpeg"}))
            return fail("缺少图像 " + key);
        if (pictures.contains(key))
            return true;
        Image decoded;
        if (!decode(*this, key, decoded))
            return fail("图像无效 " + key);
        pictures.emplace(key, make_pair(decoded.w, decoded.h));
        return true;
    }
    bool sound(string &key) const {
        if (!resolve(key, {".wav", ".ogg"}))
            return fail("缺少音频 " + key);
        if (key.size() <= 4)
            return false;
        auto stem = key.substr(0, key.size() - 4);
        if (find(stem + ".wav") && find(stem + ".ogg"))
            return fail("音轨重名 " + stem);
        if (!sounds.contains(key)) {
            Track test(decoder);
            if (!test.open(*this, stem, false) ||
                (!test.ogg && (!test.wavSize || test.wavSize % (2 * test.channels))) ||
                !test.refill())
                return fail("音频无效 " + key);
            sounds.insert(key);
        }
        key = std::move(stem);
        return true;
    }
    bool film(string &key) const {
        key = resourceName(key);
        auto file = find(key);
        if (!file)
            return fail("缺少视频 " + key);
        if (films.contains(key))
            return true;
        Movie movie;
        if (!movie.open(*file))
            return fail("不支持的视频封装 " + key);
        while (movie.next()) {
        }
        if (!movie.finished())
            return fail("视频不完整 " + key);
        films[key] = u32(ceil(movie.frames * 1000. / movie.fps));
        return true;
    }
};
} // namespace cherry
