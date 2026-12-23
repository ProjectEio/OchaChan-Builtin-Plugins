#pragma once
#include "package.hpp"
#include "isd.hpp"
#include "runtime/reader.hpp"

namespace winters {
struct Runtime : Reader<Player, Program> {
    Runtime() : Reader("winters") {}
    int onParse(ocha_session env) {
        stop();
        path = ocha_data_dir(env);
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        auto full = path + "/" + entry;
        auto base = entry.substr(0, entry.rfind('/') + 1);
        using namespace ocha::pack;
        MountedPack pack;
        if (!mountArchive<mountWintersIfp>(full.c_str(), pack))
            return ocha_index_only(env, "Winters 资源包结构不完整或版本不支持");
        const auto &first = pack.entries.front();
        if (lower(entry.substr(base.size())) != "scr.ifp" || first.name != "entry_0.isd") {
            auto msg = pack.format + " 目录共 " + to_string(pack.entries.size()) +
                       " 个条目，缺少 SCR.IFP 的 0 号脚本";
            return ocha_index_only(env, msg.c_str());
        }
        if (first.size > 16u << 20 || first.offset > UINT32_MAX)
            return ocha_index_only(env, "Winters 主脚本超出限制");
        auto list = ocha_list_files(env, ".ogg");
        char file[1025];
        while (ocha_next_path(&list, file, sizeof file) > 0) {
            string name = file;
            if (!name.starts_with(base) || !ocha_valid_path(file))
                continue;
            auto key = lower(name.substr(name.rfind('/') + 1));
            auto source = path + "/" + name;
            auto size = fileSize(source);
            if (!size || size > 32u << 20 || arc.files.size() >= 131072 ||
                !arc.files.emplace(key, Entry{source, 0, u32(size)}).second)
                return ocha_index_only(env, "Winters 音频文件为空、超限或同名");
        }
        auto data = Entry{full, u32(first.offset), u32(first.size)}.read(16u << 20);
        if (!arc.parse(data)) {
            if (arc.unsupported) {
                char msg[128];
                snprintf(msg, sizeof(msg), "Winters 主脚本在 0x%zX 使用了尚未实现的指令 0x%04X",
                         arc.unsupported, arc.unit.code[(arc.unsupported - 16) / 8].op);
                return ocha_index_only(env, msg);
            }
            return ocha_index_only(env, "Winters ISD 版本、文本表、分支目标或语音暂不支持");
        }
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "Winters IAGS ISD 02");
        return OCHA_READY;
    }
};
} // namespace winters
