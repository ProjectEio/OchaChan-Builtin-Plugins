#pragma once
#include "package.hpp"
#include "program.hpp"
#include "runtime/reader.hpp"

namespace ism {
struct Runtime : Reader<Player, Program> {
    Runtime() : Reader("ism") {}
    int onParse(ocha_session env) {
        stop();
        path = ocha_data_dir(env);
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        auto prefix = entry.substr(0, entry.rfind('/') + 1);
        Entry script{};
        if (lower(entry).ends_with(".isa")) {
            char file[1025];
            auto list = ocha_list_files(env, ".isa");
            size_t total = 0;
            while (ocha_next_path(&list, file, sizeof(file)) > 0) {
                string name = file;
                if (name.substr(0, name.rfind('/') + 1) != prefix || !ocha_valid_path(file))
                    continue;
                auto full = path + "/" + name;
                ocha::pack::MountedPack pack;
                if (!ocha::pack::mountArchive<ocha::pack::mountIsmIsa>(full.c_str(), pack))
                    return ocha_index_only(env, "ISM 资源包结构不完整或版本不支持");
                total += pack.entries.size();
                if (total > 262144)
                    return ocha_index_only(env, "ISM 目录过大");
                for (auto &item : pack.entries) {
                    if (lower(item.name) != "system.ism")
                        continue;
                    if (!script.path.empty())
                        return ocha_index_only(env, "存在多个 SYSTEM.ISM 入口");
                    script = {full, u32(item.offset), u32(item.size)};
                }
            }
            if (script.path.empty()) {
                auto reason = "ISM 目录共 " + to_string(total) + " 个条目，缺少 SYSTEM.ISM";
                return ocha_index_only(env, reason.c_str());
            }
        } else {
            auto full = path + "/" + entry;
            auto size = fileSize(full);
            if (size > 16u << 20)
                return ocha_index_only(env, "ISM 脚本过大");
            script = {full, 0, u32(size)};
        }
        if (!arc.parse(script.read(16u << 20)))
            return ocha_index_only(env, "ISM 脚本格式、指令或跳转目标不支持");
        if (!Player::validate(arc))
            return ocha_index_only(env, "ISM 执行栈异常、超限或缺少完整显示与退出指令");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "ISM SCRIPT");
        return OCHA_READY;
    }
};
} // namespace ism
