#pragma once
#include "package.hpp"
#include "scenario.hpp"
#include "runtime/reader.hpp"

namespace xuse {
struct Runtime : Reader<Player, Script> {
    Runtime() : Reader("xuse") {}
    int onParse(ocha_session env) {
        stop();
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        path = ocha_data_dir(env);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        auto full = path + "/" + entry;
        auto name = lower(entry);
        bool smk = name.ends_with(".cd3");
        Bytes raw;
        if (smk || name.ends_with(".cd")) {
            auto n = fileSize(full);
            if (!n || n > 32u << 20)
                return smk ? ocha_index_only(env, "CD3 文件过大") : OCHA_DECLINED;
            raw = Entry{full, 0, u32(n)}.read();
            if (!smk && !Script::layout(raw))
                return OCHA_DECLINED;
            auto list = ocha_list_files(env, smk ? ".cd3" : ".cd");
            char file[1025];
            auto prefix = entry.substr(0, entry.rfind('/') + 1);
            while (ocha_next_path(&list, file, sizeof(file)) > 0)
                if (entry != file && string_view(file).starts_with(prefix))
                    return ocha_index_only(env, "多个 Xuse 场景需要完整的入口调度表");
        } else {
            if (!name.ends_with(".xarc"))
                return ocha_index_only(env, "暂未支持该 Xuse 归档中的场景版本");
            ocha::pack::MountedPack pack;
            if (!ocha::pack::mountArchive<ocha::pack::mountXuseXarc>(full.c_str(), pack))
                return ocha_index_only(env, "XARC 资源包结构不完整或版本不支持");
            // XARC entry names are not required. Match the native SMK header in
            // the bounded member itself, never free-form strings in an archive.
            array<u8, 8> header{};
            for (auto &item : pack.entries) {
                if (item.size < header.size())
                    continue;
                if (ocha::runtime::readFileAt(full.c_str(), item.offset, header.data(),
                                              header.size()) != int(header.size()))
                    return ocha_index_only(env, "XARC 条目读取失败");
                if (memcmp(header.data(), "SMK ", 4) || le(header.data() + 4) != 0x10000)
                    continue;
                if (!raw.empty() || item.offset > UINT32_MAX || item.size > 32u << 20)
                    return ocha_index_only(env, "XARC 多场景或资源过大");
                raw = Entry{full, u32(item.offset), u32(item.size)}.read();
                if (raw.empty())
                    return ocha_index_only(env, "XARC 场景读取失败");
                smk = true;
            }
            if (raw.empty()) {
                string reason = "XARC 目录共 " + to_string(pack.entries.size()) +
                                " 个条目，未找到独立 SMK 场景";
                return ocha_index_only(env, reason.c_str());
            }
        }
        if (!(smk ? arc.cd3(raw) : arc.cd(raw, entry)))
            return ocha_index_only(env, "Xuse 场景校验、指令、文本或跳转不受支持");
        arc.fingerprint = ocha::runtime::fnv1a(raw.data(), u32(raw.size()));
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, smk ? "Xuse SMK CD3" : "Xuse CD");
        return OCHA_READY;
    }
};
} // namespace xuse
