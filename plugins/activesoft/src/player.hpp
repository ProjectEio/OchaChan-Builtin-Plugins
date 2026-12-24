#pragma once
#include "package.hpp"
#include "renderer.hpp"

namespace activesoft {
using Base = Reader<Player, Program, struct Runtime, ReaderSaves<Record>, Sound, Renderer>;
struct Runtime : Base {
    Runtime() : Base("activesoft") {}
    bool transientPage() const {
        return player.waitMs > 0 || player.request != Player::Modal::None;
    }
    bool prepareBookmark() {
        if (player.request != Player::Modal::None) {
            show(player.request == Player::Modal::Save ? Panel::Save : Panel::Load);
            return false;
        }
        return !player.waitMs && player.screen.saveEnabled;
    }
    void onPage() {
        if (!player.choices.empty()) {
            auto it = player.screen.layout.find(0x484);
            if (it != player.screen.layout.end() && !it->second.empty())
                focus = clamp(it->second.front(), 0, int(player.choices.size()) - 1);
        }
    }
    bool customFrame(float, bool &playing) {
        if (!inBackground && reading() && !hidden && player.waitMs) {
            if (elapsed >= player.waitMs || automatic == 2)
                next();
            playing |= !atTitle && player.waitMs > 0;
        }
        return false;
    }
    bool extraAction(int command) {
        if (atTitle)
            return false;
        if (panel != Panel::None && player.request != Player::Modal::None &&
            (command == OCHA_ACT_BACK || command == Close)) {
            show(Panel::None);
            next();
            return true;
        }
        if (panel == Panel::None && !hidden && player.waitMs &&
            (command == OCHA_ACT_CONFIRM || command == OCHA_ACT_BACK)) {
            bool right = command == OCHA_ACT_BACK;
            if (player.interrupt(right) || !right) {
                next();
                return true;
            }
        }
        return false;
    }
    int onTimer(ocha_session h, ocha_event e) {
        if (player.waitMs)
            return 0;
        return Base::onTimer(h, e);
    }
    void extraButtons(vector<Button> &items) const {
        if (!reading())
            return;
        erase_if(items, [&](auto &b) {
            if (b.command >= Option)
                return false;
            if (!player.screen.saveEnabled &&
                (b.command == OCHA_ACT_SAVE || b.command == OCHA_ACT_QSAVE))
                return true;
            if (!player.screen.historyEnabled && b.command == OCHA_ACT_LOG)
                return true;
            return player.waitMs || player.screen.hidden || player.screen.blockMenu;
        });
    }
    bool customScreen() {
        if (!reading())
            return false;
        if (stage.ready)
            stage.scene(arc, player, previous, fade, u64(elapsed), u64(previousTime));
        if (hidden)
            return true;
        auto &screen = player.screen;
        for (const auto &run : screen.lines) {
            float x = 160.f + run.x * 1.5f, y = run.y * 1.5f,
                  points = clamp(run.points, 6, 96) * 1.5f;
            auto color = [](u32 c) {
                return 0xff000000 | ((c & 255) << 16) | (c & 65280) | ((c >> 16) & 255);
            };
            label(run.value, x + 2, y + 2, points, 960.f, color(run.shadow));
            label(run.value, x, y, points, 960.f, color(run.color));
        }
        if (!player.text.empty() && !screen.hidden)
            dialogue();
        return true;
    }

    int onParse(ocha_session env) {
        if (!beginParse(env, entry))
            return OCHA_API_ERROR;
        const string path = ocha_data_dir(env);
        string base = entry.substr(0, entry.rfind('/') + 1);
        Entry script{};
        size_t total = 0;
        auto add = [&](string name, const string &file, u64 offset, u64 size) {
            name = lower(name);
            if (!name.ends_with(".hgo") && !name.ends_with(".wav") && !name.ends_with(".edt") &&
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
            return ocha_index_only(env, arc.failure.c_str());
        if (!Player::validate(arc))
            return ocha_index_only(env, arc.failure.c_str());
        return ready(env, "A98SYS HGO");
    }
};
} // namespace activesoft
