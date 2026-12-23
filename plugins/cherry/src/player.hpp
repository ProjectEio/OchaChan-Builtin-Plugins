#pragma once
#include "package.hpp"
#include "scenario.hpp"
#include "runtime/reader.hpp"

namespace cherry {
struct Runtime : Reader<Player, Script> {
    Runtime() : Reader("cherry") {}
    int onParse(ocha_session env) {
        stop();
        path = ocha_data_dir(env);
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        const auto folder = entry.substr(0, entry.rfind('/') + 1);
        const auto full = path + "/" + entry;
        Entry scene{};
        char file[1025];
        auto addMedia = [&](string key, const Entry &asset) {
            key = resourceName(key);
            if (!key.ends_with(".bmp") && !key.ends_with(".wav"))
                return true;
            if (arc.files.contains(key))
                return false;
            arc.put(key, asset);
            return true;
        };
        for (auto ext : {".bmp", ".wav"}) {
            auto media = ocha_list_files(env, ext);
            while (ocha_next_path(&media, file, sizeof(file)) > 0) {
                if (!ocha_valid_path(file) || !string_view(file).starts_with(folder))
                    continue;
                string source = path + "/" + file;
                auto size = fileSize(source);
                if (size > 32u << 20)
                    continue;
                if (!addMedia(string(file).substr(folder.size()), {source, 0, u32(size)}))
                    return ocha_index_only(env, "GsWin 媒体文件重名");
            }
        }
        if (lower(entry).ends_with(".scw")) {
            auto scripts = ocha_list_files(env, ".scw");
            while (ocha_next_path(&scripts, file, sizeof(file)) > 0)
                if (entry != file && string_view(file).starts_with(folder))
                    return ocha_index_only(env, "GsWin 多脚本调度尚未支持");
            auto n = fileSize(full);
            if (n > 32u << 20)
                return ocha_index_only(env, "GsWin 脚本过大");
            scene = {full, 0, u32(n)};
        } else {
            auto files = ocha_list_files(env, ".pak");
            size_t total = 0;
            while (ocha_next_path(&files, file, sizeof(file)) > 0) {
                string name = file;
                if (name.substr(0, name.rfind('/') + 1) != folder || !ocha_valid_path(file))
                    continue;
                auto packPath = path + "/" + name;
                array<u8, 16> header{};
                if (ocha::runtime::readFileAt(packPath.c_str(), 0, header.data(), header.size()) !=
                    int(header.size())) {
                    if (name == entry)
                        return ocha_index_only(env, "Cherry 资源包结构不完整");
                    continue;
                }
                bool gs = !memcmp(header.data(), "DataPack5", 9);
                if (!gs && memcmp(header.data(), "CHERRY PACK ", 12))
                    continue;
                MountedPack pack;
                if (!(gs ? mountArchive<mountDataPack5>(packPath.c_str(), pack)
                         : mountArchive<mountCherryPak>(packPath.c_str(), pack)))
                    return ocha_index_only(env, "Cherry 资源包结构不完整或版本不支持");
                total += pack.entries.size();
                if (total > 262144)
                    return ocha_index_only(env, "Cherry 目录过大");
                for (const auto &item : pack.entries) {
                    if (item.offset <= UINT32_MAX && item.size <= 32u << 20 &&
                        !addMedia(utf8(item.name), {packPath, u32(item.offset), u32(item.size)}))
                        return ocha_index_only(env, "GsWin 包内媒体文件重名");
                    if (item.size < 7)
                        continue;
                    if (ocha::runtime::readFileAt(packPath.c_str(), item.offset, header.data(),
                                                  7) != 7)
                        return ocha_index_only(env, "Cherry 条目读取失败");
                    if (memcmp(header.data(), "Scw5.x\0", 7))
                        continue;
                    if (!scene.path.empty() || item.offset > UINT32_MAX || item.size > 32u << 20)
                        return ocha_index_only(env, "GsWin 多脚本调度或超大脚本尚未支持");
                    scene = {packPath, u32(item.offset), u32(item.size)};
                }
            }
            if (scene.path.empty()) {
                auto msg = "Cherry 目录共 " + to_string(total) + " 个条目，未找到 Scw5.x 脚本";
                return ocha_index_only(env, msg.c_str());
            }
        }
        if (!arc.parse(scene.read(32u << 20)))
            return ocha_index_only(env, "GsWin 5 指令、参数、索引或媒体不受支持");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "GsWin Scw5.x");
        return OCHA_READY;
    }
};
} // namespace cherry
