#pragma once
#include "package.hpp"
#include "scenario.hpp"
#include "runtime/reader.hpp"

namespace nekopack {
struct Runtime : Reader<Player, Script> {
    Runtime() : Reader("nekopack") {}
    int onParse(ocha_session env) {
        stop();
        path = ocha_data_dir(env);
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        auto full = path + "/" + entry;
        if (lower(entry).ends_with(".dat")) {
            ocha::pack::MountedPack pack;
            if (!ocha::pack::mountArchive<ocha::pack::mountNekopackHeader>(full.c_str(), pack))
                return ocha_index_only(env, "NEKOPACK 资源包结构不完整或版本不支持");
            return ocha_index_only(env, "已读取 NEKOPACK 文件头，包内脚本暂不能运行");
        }
        auto n = fileSize(full);
        if (!n || n > 4u << 20 || !arc.parse(Entry{full, 0, u32(n)}.read(4u << 20)))
            return ocha_index_only(env, "NEKOPACK 独立剧本的角色、正文、脚本命令或宏暂不支持");
        ocha_set(env, OCHA_FIELD_RUNTIME, "NEKOPACK V3 text");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        return OCHA_READY;
    }
};
} // namespace nekopack
