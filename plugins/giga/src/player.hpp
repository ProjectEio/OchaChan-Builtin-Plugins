#pragma once
#include "package.hpp"
#include "scenario.hpp"
#include "runtime/reader.hpp"

namespace giga {
struct Runtime : Reader<Player, Script> {
    Runtime() : Reader("giga") {}
    int onParse(ocha_session env) {
        stop();
        path = ocha_data_dir(env);
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        auto full = path + "/" + entry;
        Entry script{};
        if (lower(entry).ends_with(".gxp")) {
            // Locate the engine's bytecode package within this game only.
            const auto prefix = entry.substr(0, entry.rfind('/') + 1);
            auto files = ocha_list_files(env, ".gxp");
            char item[1025];
            while (ocha_next_path(&files, item, sizeof(item)) > 0) {
                if (lower(item) == lower(prefix + "bincode.gxp") && ocha_valid_path(item)) {
                    full = path + "/" + item;
                    break;
                }
            }
            ocha::pack::MountedPack pack;
            if (!ocha::pack::mountArchive<ocha::pack::mountGigaGxp>(full.c_str(), pack))
                return ocha_index_only(env, "GXP 资源包结构不完整或版本不支持");
            for (auto &member : pack.entries) {
                auto name = lower(member.name);
                if (name != "moacode.mwb" && name != "bincode/moacode.mwb")
                    continue;
                if (!script.path.empty() || member.offset > UINT32_MAX || member.size > 32u << 20)
                    return ocha_index_only(env, "GXP 脚本入口不唯一或过大");
                script = {full, u32(member.offset), u32(member.size)};
            }
            if (script.path.empty())
                return ocha_index_only(env, "已读取 GXP 文件头，未找到可直接读取的 moacode.mwb");
        } else {
            auto n = fileSize(full);
            if (n > 32u << 20)
                return ocha_index_only(env, "ZMOA 脚本过大");
            script = {full, 0, u32(n)};
        }
        if (!arc.parse(script.read(32u << 20)))
            return ocha_index_only(env, "ZMOA 版本、命令、参数或文本块不支持");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "AVGEngine V2 ZMOA");
        return OCHA_READY;
    }
};
} // namespace giga
