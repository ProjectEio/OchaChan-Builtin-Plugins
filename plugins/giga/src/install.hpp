#pragma once
#include "package.hpp"
#include "scenario.hpp"

namespace giga {
struct Installation {
    Script &game;
    const string &root;
    Entry script{};
    bool ogg = false;
    u32 records = 0;
    bool add(string name, const Entry &member) {
        name = resourceName(name);
        if (!ocha_valid_path(name.c_str()))
            return game.fail("无效的 GXP 文件名");
        if (++records > 300000)
            return game.fail("GXP 条目过多");
        if (name == "moacode.mwb" || name == "bincode/moacode.mwb") {
            if (!script.path.empty() || !member.size || member.size > 32u << 20)
                return game.fail("GXP 脚本入口重名或大小无效");
            script = member;
            return true;
        }
        if (!name.ends_with(".png") && !name.ends_with(".jpg") && !name.ends_with(".jpeg") &&
            !name.ends_with(".bmp") && !name.ends_with(".wav") && !name.ends_with(".ogg"))
            return true;
        if (!member.size || game.files.contains(name))
            return game.fail("GXP 媒体为空或重名 " + name);
        if (name.ends_with(".ogg"))
            ogg = true;
        game.put(name, member);
        return true;
    }
    bool pack(const string &path) {
        u8 h[48];
        int n = ocha::runtime::readFileAt(path.c_str(), 0, h, sizeof h);
        if (n != sizeof h || memcmp(h, "GXP\0", 4))
            return game.fail("GXP 包头不完整");
        if (le(h + 4) != 100 || le(h + 8) != 0x10203040)
            return game.fail("GXP 版本不支持");
        if (le(h + 20))
            return game.fail("GXP 目录受保护，无法直接读取");
        ocha::pack::MountedPack index;
        if (!ocha::pack::mountArchive<ocha::pack::mountGigaGxp>(path.c_str(), index))
            return game.fail("GXP 资源目录或数据范围无效");
        for (const auto &file : index.entries) {
            if (file.size > UINT32_MAX)
                return game.fail("GXP 条目过大");
            Entry e{path, 0, u32(file.size)};
            if (file.offset > UINT32_MAX) {
                e.unpack = [path, offset = file.offset, len = e.size]() {
                    Bytes b(len);
                    if (ocha::runtime::readFileAt(path.c_str(), offset, b.data(), len) != int(len))
                        b.clear();
                    return b;
                };
            } else
                e.offset = u32(file.offset);
            if (!add(file.name, e))
                return false;
        }
        return true;
    }
    bool load(ocha_session env, const string &entry) {
        auto prefix = entry.substr(0, entry.rfind('/') + 1);
        if (lower(entry).ends_with("bincode/moacode.mwb") &&
            (lower(prefix) == "bincode/" || lower(prefix).ends_with("/bincode/")))
            prefix.resize(prefix.size() - 8);
        char name[1025];
        for (auto ext : {".mwb", ".gxp", ".bmp", ".jpg", ".jpeg", ".png", ".wav", ".ogg"}) {
            auto paths = ocha_list_files(env, ext);
            while (ocha_next_path(&paths, name, sizeof name) > 0) {
                if (!ocha_valid_path(name) || !string_view(name).starts_with(prefix))
                    continue;
                auto file = string(name).substr(prefix.size());
                auto path = root + "/" + name;
                if (lower(file).ends_with(".gxp")) {
                    if (file.find('/') == string::npos && !pack(path))
                        return false;
                    continue;
                }
                auto n = fileSize(path);
                if (n > UINT32_MAX)
                    return game.fail("GXP 独立资源超限");
                if (!add(file, {path, 0, u32(n)}))
                    return false;
            }
        }
        if (script.path.empty())
            return game.fail("未找到 moacode.mwb");
        if (!game.parse(script.read()))
            return false;
        if (ogg)
            game.decoder.load(env);
        bool valid = Player::validate(game);
        if (game.decoder.handle)
            ocha_lib_close(env, game.decoder.handle);
        game.decoder = {};
        if (!valid)
            return game.fail(game.failure.empty() ? "MOA 入口不可用" : game.failure);
        return true;
    }
};
} // namespace giga
