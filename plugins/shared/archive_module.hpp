#pragma once
#include "formats.hpp"
#include "archive_index.hpp"

// Registration only. The plugin owns all directory parsing and validation.
// A directory or header is never a playable entry.
template <auto mount, bool directory = true>
int ocha_register_package(ocha_module_env env, ocha_exports out) {
    return ocha_register_spec(env, out, [](ocha_session s) {
        auto entry = ocha_get(s, OCHA_FIELD_ENTRY);
        char path[2048];
        if (!ocha_valid_path(entry) ||
            !ocha::runtime::joinPath(path, sizeof(path), ocha_data_dir(s), entry))
            return OCHA_API_ERROR;
        ocha::pack::MountedPack pack;
        if (!ocha::pack::mountArchive<mount>(path, pack))
            return ocha_index_only(s, "资源包结构不完整或版本不支持，未启动游戏");
        char reason[256];
        if constexpr (directory)
            snprintf(reason, sizeof(reason), "已校验 %s 目录，共 %u 个条目，尚无剧本运行时",
                     pack.format.c_str(), unsigned(pack.entries.size()));
        else
            snprintf(reason, sizeof(reason), "已读取 %s 文件头，尚未解析游戏剧本",
                     pack.format.c_str());
        return ocha_index_only(s, reason);
    });
}

template <auto mount> int ocha_register_header(ocha_module_env env, ocha_exports out) {
    return ocha_register_package<mount, false>(env, out);
}
