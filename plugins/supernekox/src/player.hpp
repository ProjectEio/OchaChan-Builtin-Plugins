#pragma once
#include "machine.hpp"
#include "runtime/reader.hpp"

namespace supernekox {
struct Runtime : Reader<Player, Program> {
    Runtime() : Reader("supernekox") {}
    int onStart(ocha_session env, ocha_event event) {
        arc.output = env;
        return Reader::onStart(env, event);
    }
    int onParse(ocha_session env) {
        stop();
        path = ocha_data_dir(env);
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        auto full = path + "/" + entry;
        using namespace ocha::pack;
        if (lower(entry).ends_with(".gpc")) {
            MountedPack pack;
            if (!mountArchive<mountSuperNekoXGpc7>(full.c_str(), pack))
                return ocha_index_only(env, "Super NekoX 资源包结构不完整或版本不支持");
            auto msg =
                "Gpc7 目录共 " + to_string(pack.entries.size()) + " 个条目，缺少 START_UP.SNX";
            return ocha_index_only(env, msg.c_str());
        }
        size_t n = fileSize(full);
        if (!n || n > 65539 || !arc.parse(Entry{full, 0, u32(n)}.read()))
            return ocha_index_only(env, "START_UP.SNX 压缩数据、配置头或字符串表不完整");
        auto base = entry.substr(0, entry.rfind('/') + 1);
        char file[1025];
        auto files = ocha_list_files(env, ".gpc");
        size_t total = 0;
        while (ocha_next_path(&files, file, sizeof file) > 0) {
            string name = file;
            if (name.substr(0, name.rfind('/') + 1) != base || !ocha_valid_path(file))
                continue;
            auto key = lower(name.substr(base.size()));
            auto [it, fresh] = arc.archives.try_emplace(key);
            if (!fresh ||
                !mountArchive<mountSuperNekoXGpc7>((path + "/" + name).c_str(), it->second) ||
                (total += it->second.entries.size()) > 262144)
                return ocha_index_only(env, "Super NekoX 包重复、目录过大或条目越界");
        }
        if (!Player::validate(arc))
            return ocha_index_only(env, arc.error.empty() ? "SNX 执行分支无效或超限"
                                                          : arc.error.c_str());
        ocha_set(env, OCHA_FIELD_RUNTIME, "Super NekoX SNX");
        title = arc.boot.title.empty() ? ocha_get(env, OCHA_FIELD_TITLE) : arc.boot.title;
        return OCHA_READY;
    }
};
} // namespace supernekox
