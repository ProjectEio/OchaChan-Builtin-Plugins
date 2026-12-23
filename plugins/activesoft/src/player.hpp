#pragma once
#include "package.hpp"
#include "machine.hpp"

namespace activesoft {
struct Runtime : Reader<Player, Program> {
    Runtime() : Reader("activesoft") {}
    int onParse(ocha_session env) {
        stop();
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        path = ocha_data_dir(env);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        string base = entry.substr(0, entry.rfind('/') + 1);
        Entry script{};
        size_t total = 0;
        auto add = [&](string name, const string &file, u64 offset, u64 size) {
            name = lower(name);
            if (name != "start.hgo" && !name.ends_with(".wav") && !name.ends_with(".edt") &&
                !name.ends_with(".ed8") && !name.ends_with(".sal"))
                return true;
            if (offset > UINT32_MAX || !size || size > (32u << 20))
                return false;
            Entry e{file, u32(offset), u32(size)};
            if (name == "start.hgo") {
                if (!script.path.empty())
                    return false;
                script = e;
            } else if (!arc.files.emplace(name, e).second)
                return false;
            return true;
        };
        for (auto ext : {".hgo", ".wav", ".edt", ".ed8", ".sal", ".pak"}) {
            char file[1025];
            auto list = ocha_list_files(env, ext);
            while (ocha_next_path(&list, file, sizeof file) > 0) {
                string name = file;
                if (name.substr(0, name.rfind('/') + 1) != base || !ocha_valid_path(file))
                    continue;
                auto key = lower(name.substr(base.size()));
                auto full = path + "/" + name;
                if (!key.ends_with(".pak")) {
                    if (!add(key, full, 0, fileSize(full)))
                        return ocha_index_only(env, "A98SYS 脚本或媒体重复、为空或超出限制");
                    continue;
                }
                array<u8, 8> header{};
                bool adpack = ocha::runtime::readFileAt(full.c_str(), 0, header.data(), 8) == 8 &&
                              !memcmp(header.data(), "ADPACK", 6);
                if (!adpack && key != "a98sys.pak" && key != "a98fast.pak")
                    continue;
                ocha::pack::MountedPack pack;
                using namespace ocha::pack;
                if (!(adpack ? mountArchive<mountAdpack32>(full.c_str(), pack)
                             : mountArchive<mountA98Sys>(full.c_str(), pack)))
                    return ocha_index_only(env, "ActiveSoft 资源包结构不完整或版本不支持");
                total += pack.entries.size();
                if (total > 262144)
                    return ocha_index_only(env, "A98SYS 目录过大");
                for (auto &m : pack.entries)
                    if (!add(utf8(m.name), full, m.offset, m.size))
                        return ocha_index_only(env, "A98SYS 包内脚本或媒体不唯一或超出限制");
            }
        }
        if (script.path.empty()) {
            auto msg = "ActiveSoft 目录共 " + to_string(total) + " 个条目，缺少 START.HGO";
            return ocha_index_only(env, msg.c_str());
        }
        if (!arc.parse(script.read(16u << 20)))
            return ocha_index_only(env, "HGO 入口、指令、选择链、媒体或分支地址尚不支持");
        if (!Player::validate(arc))
            return ocha_index_only(env, "HGO 存在无法完成的执行分支或运行超限");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "A98SYS HGO");
        return OCHA_READY;
    }
};
} // namespace activesoft
