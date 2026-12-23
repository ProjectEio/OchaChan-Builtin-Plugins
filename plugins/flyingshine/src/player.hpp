#pragma once
#include "package.hpp"
#include "machine.hpp"
#include "runtime/reader.hpp"

namespace flyingshine {
struct Runtime : Reader<Player, Program> {
    Runtime() : Reader("flyingshine") {}
    bool checkMedia(ocha_session env) const {
        set<string> checked;
        for (const auto &cmd : arc.code) {
            if (cmd.op != Op::Graphic && cmd.op != Op::Audio)
                continue;
            if (!checked.insert(cmd.name).second)
                continue;
            if (cmd.op == Op::Graphic) {
                Image picture;
                if (!loadImage(arc, cmd.name, picture))
                    return false;
                continue;
            }
            Vorbis codec;
            if (arc.find(cmd.name + ".ogg"))
                codec.load(env);
            bool decoded;
            {
                Track audio(codec);
                decoded = audio.open(arc, cmd.name, false) && audio.refill() && audio.frames > 0;
            }
            if (codec.handle)
                ocha_lib_close(env, codec.handle);
            if (!decoded)
                return false;
        }
        return true;
    }
    int onParse(ocha_session env) {
        stop();
        path = ocha_data_dir(env);
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        string base = entry.substr(0, entry.rfind('/') + 1);
        constexpr const char *extensions[] = {".dsf",  ".def", ".bmp", ".png", ".jpg",
                                              ".jpeg", ".wav", ".ogg", ".pd"};
        auto add = [&](string key, const string &full, u64 offset, u64 length) {
            key = lower(key);
            if (!ocha_valid_path(key.c_str()) || key.find_first_of("/\\") != string::npos ||
                key.find("\xef\xbf\xbd") != string::npos)
                return false;
            if (none_of(begin(extensions), end(extensions) - 1,
                        [&](const char *s) { return key.ends_with(s); }))
                return true;
            if (!length || length > 32u << 20 || offset > UINT32_MAX || arc.files.size() >= 200000)
                return false;
            return arc.files.emplace(key, Entry{full, u32(offset), u32(length)}).second;
        };
        size_t count = 0;
        for (auto ext : extensions) {
            char file[1025];
            auto list = ocha_list_files(env, ext);
            while (ocha_next_path(&list, file, sizeof file) > 0) {
                string name = file;
                if (name.substr(0, name.rfind('/') + 1) != base || !ocha_valid_path(file))
                    continue;
                auto full = path + "/" + name;
                if (!lower(name).ends_with(".pd")) {
                    if (!add(name.substr(base.size()), full, 0, fileSize(full)))
                        return ocha_index_only(env, "Flying Shine 文件重复、为空或超出限制");
                    continue;
                }
                using namespace ocha::pack;
                MountedPack pack;
                if (!mountArchive<mountFlyingShinePd>(full.c_str(), pack))
                    return ocha_index_only(env, "Flying Shine 资源包结构不完整或版本不支持");
                count += pack.entries.size();
                if (count > 262144)
                    return ocha_index_only(env, "Flying Shine 目录过大");
                if (pack.format != "FlyingShine PackOnly") {
                    auto msg = "PackPlus 目录共 " + to_string(pack.entries.size()) +
                               " 个条目，暂不支持执行";
                    return ocha_index_only(env, msg.c_str());
                }
                for (auto &m : pack.entries)
                    if (!add(utf8(m.name), full, m.offset, m.size))
                        return ocha_index_only(env, "PD 条目重名、路径无效或大小超出限制");
            }
        }
        if (!arc.find("start.dsf"))
            return ocha_index_only(env, "Flying Shine 缺少 START.DSF 入口");
        if (!arc.parse())
            return ocha_index_only(env, "DSF 脚本指令、资源引用或控制流暂不支持");
        if (!Player::validate(arc))
            return ocha_index_only(env, "DSF 存在未完成的路线或执行超限");
        if (!checkMedia(env))
            return ocha_index_only(env, "DSF 引用的图像或声音无法解码");
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, "Flying Shine DSF");
        return OCHA_READY;
    }
};
} // namespace flyingshine
