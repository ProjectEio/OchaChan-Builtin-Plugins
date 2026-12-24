#pragma once
#include "player.hpp"
#include "runtime/reader.hpp"
namespace lambda_cls {
using BaseReader = ocha::playback::Reader<Player, Program, struct Runtime>;
struct Runtime : BaseReader {
    Runtime() : BaseReader("lambda") {}
    int onParse(ocha_session h) {
        stop();
        entry = ocha_get(h, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        const string path = string(ocha_data_dir(h)) + "/";
        using namespace ocha::pack;
        MountedPack first;
        if (!mountArchive<mountLambdaCls>((path + entry).c_str(), first))
            return ocha_index_only(h, "Lambda 资源包结构不完整或版本不支持");
        auto dir = entry.substr(0, entry.rfind('/') + 1);
        auto leaf = lower(entry.substr(dir.size()));
        map<string, string> files;
        auto it = ocha_list_files(h, ".dat");
        char rel[1025];
        while (ocha_next_path(&it, rel, sizeof(rel)) > 0) {
            string name = rel;
            if (!ocha_valid_path(rel) || name.substr(0, name.rfind('/') + 1) != dir)
                continue;
            if (!files.emplace(lower(name.substr(dir.size())), name).second)
                return ocha_index_only(h, "Lambda 目录中有重名数据包");
        }
        vector<string> order;
        for (auto &[key, local] : files) {
            if (key != "boot.dat" && !key.ends_with("_boot.dat"))
                continue;
            vector<string> sequence;
            if (!Archive::manifest(path + local, sequence))
                return ocha_index_only(h, "Lambda BOOT.DAT 启动清单无效");
            if (find(sequence.begin(), sequence.end(), leaf) == sequence.end())
                continue;
            if (!order.empty())
                return ocha_index_only(h, "Lambda 当前资源包对应多个启动清单");
            order = std::move(sequence);
        }
        if (order.empty())
            return ocha_index_only(h, ("Lambda CLS_FILELINK 目录共 " +
                                       to_string(first.entries.size()) +
                                       " 个条目，缺少引用该包的 BOOT.DAT")
                                          .c_str());
        for (auto &key : order) {
            auto file = files.find(key);
            if (file == files.end())
                return ocha_index_only(h, ("Lambda 启动清单缺少资源包 " + key).c_str());
            arc.hash(key);
            if (!arc.mount(path + file->second))
                return ocha_index_only(h, arc.error.c_str());
        }
        auto programs = ocha_list_files(h, ".exe");
        while (ocha_next_path(&programs, rel, sizeof(rel)) > 0) {
            string name = rel;
            if (ocha_valid_path(rel) && name.substr(0, name.rfind('/') + 1) == dir)
                arc.catalogs.push_back(path + name);
        }
        for (auto ext : {".ogg", ".wav"}) {
            auto audio = ocha_list_files(h, ext);
            while (ocha_next_path(&audio, rel, sizeof(rel)) > 0) {
                string name = rel;
                if (!ocha_valid_path(rel) || !name.starts_with(dir))
                    continue;
                arc.addAudioPath(name.substr(dir.size()), path + name);
            }
        }
        if (!arc.compile() || !Player::verify(arc))
            return ocha_index_only(h, arc.error.c_str());
        title = ocha_get(h, OCHA_FIELD_TITLE);
        ocha_set(h, OCHA_FIELD_RUNTIME, arc.introduction.empty() ? "Lambda CLS" : "Lambda MBT0");
        return OCHA_READY;
    }
    void onPage() {}
    bool customFrame(float, bool &playing) {
        if (inBackground || !reading())
            return false;
        if (player.timer > 0 && elapsed >= player.timer)
            next();
        playing |= !atTitle && player.timer > 0;
        return false;
    }
    bool customScreen() {
        if (!canAdvance())
            return false;
        if (stage.ready)
            stage.scene(arc, player, previous, fade, u64(elapsed), u64(previousTime));
        if (player.overlay)
            stage.drawColorRect(0, 0, 1280, 720, player.overlay);
        if (!hidden && player.window && !player.text.empty())
            dialogue();
        return true;
    }
};
} // namespace lambda_cls
