#pragma once
#include "package.hpp"
#include "stack.hpp"
#include "runtime/reader.hpp"
#include "runtime/bitmap.hpp"
namespace ism {
struct Program : Resources {
    map<string, Module> modules;
    string entry, issue;
    size_t bytes = 0, ops = 0, variables = 0;
    bool fail(string reason) {
        if (issue.empty())
            issue = std::move(reason);
        return false;
    }
    bool add(string file, const Bytes &input) {
        file = resourceName(file);
        if (file.empty() || modules.size() >= 4096 || modules.contains(file) ||
            (bytes += input.size()) > 96u << 20)
            return fail("ISM 脚本重名或大小超限");
        auto &m = modules[file];
        m.name = file;
        if (!m.parse(input))
            return fail("ISM 结构或指令无效 " + file);
        if ((ops += m.ops.size()) > 2000000 || (variables += m.globals) > 1000000)
            return fail("ISM 指令或全局变量超限");
        if (m.boot != invalid) {
            if (!entry.empty())
                return fail("ISM 启动调用不唯一");
            entry = file;
        }
        auto sum = ocha::runtime::fnv1a(input.data(), u32(input.size()));
        fingerprint = modules.size() == 1 ? sum : (fingerprint * 16777619u) ^ sum;
        return true;
    }
    bool link() {
        decodeImage = decode;
        if (!entry.empty())
            return true;
        if (modules.size() == 1 && modules.begin()->second.functions.size() == 1 &&
            !modules.begin()->second.functions.front().args &&
            modules.begin()->second.exports.empty() && modules.begin()->second.imports.empty()) {
            entry = modules.begin()->first;
            return true;
        }
        return fail("ISM 目录缺少有效的启动调用");
    }
    bool parse(const Bytes &input) { return add("system.ism", input) && link(); }
    static bool decode(const Resources &files, const string &key, Image &img) {
        auto data = files.read(key);
        if (key.ends_with(".bmp"))
            return loadBitmap(data, img);
        ocha::runtime::Bitmap bitmap;
        size_t budget = 8u << 20;
        if (!key.ends_with(".png") || !bitmap.decode(data, budget))
            return false;
        img.w = bitmap.w;
        img.h = bitmap.h;
        img.rgba = std::move(bitmap.pixels);
        return true;
    }
    bool install(ocha_session env, const string &root, const string &source) {
        auto prefix = source.substr(0, source.rfind('/') + 1);
        map<string, Entry> scripts;
        size_t records = 0;
        auto collect = [&](string name, const Entry &item) {
            name = resourceName(name);
            if (++records > 300000 || !ocha_valid_path(name.c_str()))
                return fail("ISA 目录路径或数量无效");
            if (name.ends_with(".ism")) {
                if (!item.size || item.size > 16u << 20 || !scripts.emplace(name, item).second)
                    return fail("ISM 脚本重名、为空或过大 " + name);
            } else if (name.ends_with(".png") || name.ends_with(".bmp") || name.ends_with(".wav") ||
                       name.ends_with(".ogg") || name.ends_with(".isv")) {
                if (files.contains(name))
                    return fail("ISM 媒体重名 " + name);
                put(name, item);
            }
            return true;
        };
        char file[1025];
        for (auto ext : {".isa", ".ism", ".png", ".bmp", ".wav", ".ogg", ".isv"}) {
            auto list = ocha_list_files(env, ext);
            while (ocha_next_path(&list, file, sizeof file) > 0) {
                if (!ocha_valid_path(file) || !string_view(file).starts_with(prefix))
                    continue;
                string path = root + "/" + file;
                auto name = string(file).substr(prefix.size());
                if (lower(name).ends_with(".isa")) {
                    ocha::pack::MountedPack pack;
                    if (!ocha::pack::mountArchive<ocha::pack::mountIsmIsa>(path.c_str(), pack))
                        return fail("ISA 索引无效或不受支持 " + name);
                    auto dir = name.substr(0, name.rfind('/') + 1);
                    for (auto &f : pack.entries)
                        if (!collect(dir + utf8(f.name), {path, u32(f.offset), u32(f.size)}))
                            return false;
                } else {
                    auto length = fileSize(path);
                    if (length > UINT32_MAX || !collect(name, {path, 0, u32(length)}))
                        return false;
                }
            }
        }
        for (auto &[key, entry] : scripts)
            if (!add(key, entry.read()))
                return false;
        return link();
    }
};
} // namespace ism
