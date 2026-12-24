#pragma once
#include "screen.hpp"
#include "runtime/reader.hpp"
namespace e3 {
using BaseReader = ocha::playback::Reader<Player, Program, struct Runtime>;
struct Runtime : BaseReader {
    Runtime() : BaseReader("e3") {}
    Canvas canvas;
    array<unsigned, 6> generations{};
    bool complete = false;
    unsigned page = 0;
    int onParse(ocha_session h) {
        stop();
        canvas = {};
        page = 0;
        complete = false;
        generations = {};
        entry = ocha_get(h, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        const string path = string(ocha_data_dir(h)) + "/";
        using namespace ocha::pack;
        MountedPack first;
        if (!mountArchive<mountE3PackDat>((path + entry).c_str(), first))
            return ocha_index_only(h, "E3 资源包结构不完整或版本不支持");
        auto dir = entry.substr(0, entry.rfind('/') + 1);
        map<string, string> packages;
        auto items = ocha_list_files(h, ".cab");
        char rel[1025];
        while (ocha_next_path(&items, rel, sizeof(rel)) > 0) {
            string name = rel;
            if (!ocha_valid_path(rel) || name.substr(0, name.rfind('/') + 1) != dir)
                continue;
            auto stem = lower(name.substr(dir.size()));
            char head[8];
            if (ocha::runtime::readFileAt((path + name).c_str(), 0, head, 8) != 8 ||
                memcmp(head, "PackDat3", 8))
                continue;
            if (!packages.emplace(stem, name).second || packages.size() > 256)
                return ocha_index_only(h, "E3 资源包重复或数量过多");
        }
        if (!packages.contains("scp.cab"))
            return ocha_index_only(h, ("E3 PackDat3 目录共 " + to_string(first.entries.size()) +
                                       " 个条目，缺少同目录 scp.cab")
                                          .c_str());
        for (auto &[key, local] : packages) {
            if (!arc.mount(key, path + local))
                return ocha_index_only(h, arc.error.c_str());
        }
        if (!Player::verify(arc))
            return ocha_index_only(h, arc.error.c_str());
        ocha_set(h, OCHA_FIELD_RUNTIME, "E3 PackDat3 / AppAccess");
        title = ocha_get(h, OCHA_FIELD_TITLE);
        return OCHA_READY;
    }
    void silence() {
        lock_guard<mutex> hold(sound.lock);
        for (auto &track : sound.tracks)
            track.reset();
        sound.currentMusic.clear();
        generations = {};
        page = 0;
    }
    void reject(const char *reason) {
        silence();
        titleScreen();
        message(reason);
    }
    bool play(int bus, const string &key, bool loop, int group, float gain) {
        unique_ptr<Track> track;
        if (!key.empty()) {
            auto it = arc.files.find(key);
            if (it == arc.files.end())
                return false;
            // Scope playback to the file named by the script, even if multiple
            // encodings share its basename.
            Resources single;
            single.files.emplace(key, it->second);
            track = make_unique<Track>(sound.lib);
            if (!track->open(single, key.substr(0, key.size() - 4), loop))
                return false;
            track->group = group;
            track->level = clamp(gain, 0.f, 1.f);
        }
        lock_guard<mutex> hold(sound.lock);
        sound.tracks[bus].swap(track);
        return true;
    }
    void onPage() {
        complete = false;
        if (player.ended || !player.error.empty()) {
            silence();
            return;
        }
        if (!page || page + 1 != player.mark.page)
            silence();
        page = player.mark.page;
        if (!play(1, player.voice, false, 1, 1))
            return reject("E3 语音无法播放");
        for (auto &[name, l] : player.layers) {
            if (l.bus < 0 || generations[l.bus] == l.generation)
                continue;
            generations[l.bus] = l.generation;
            if (!play(l.bus, l.shown, l.loop, l.kind == Op::BgmLayer ? 0 : 2, l.at(0).volume.value))
                return reject("E3 声音无法播放");
        }
    }
    size_t shown() const {
        auto action = player.msgMove;
        if (complete || !action || !action->interval || automatic == 2)
            return player.text.size();
        return prefix(player.text, size_t(elapsed / action->interval) + 1);
    }
    bool extraAction(int action) {
        if (action == OCHA_ACT_QLOAD || action == Resume || action == NewGame ||
            (panel == Panel::Load && action >= Slot && action <= Slot + 4))
            page = 0;
        if (action == OCHA_ACT_CONFIRM && !atTitle && !automatic && !hidden &&
            panel == Panel::None && player.choices.empty() && shown() < player.text.size()) {
            complete = true;
            return true;
        }
        return false;
    }
    bool customFrame(float, bool &playing) {
        if (inBackground || !reading())
            return false;
        if (player.timer && elapsed >= player.timer)
            next();
        if (atTitle)
            return false;
        {
            lock_guard<mutex> hold(sound.lock);
            for (auto &[id, l] : player.layers) {
                if (l.bus < 0 || !sound.tracks[l.bus])
                    continue;
                auto &track = sound.tracks[l.bus];
                track->level = clamp(l.at(float(elapsed * .06)).volume.value, 0.f, 1.f);
                if (!track->level && (!l.move || elapsed >= milliseconds(l.move->length)))
                    track.reset();
            }
        }
        playing |= player.timer > 0 || elapsed < player.animation || shown() < player.text.size();
        return false;
    }

    bool customScreen() {
        if (!reading())
            return false;
        View view(player);
        if (stage.ready) {
            if (!canvas.render(player, elapsed, hidden)) {
                reject("E3 画面合成失败");
                return true;
            }
            auto tex =
                stage.uploadTexture(canvas.frame.data(), u32(player.width), u32(player.height));
            if (!tex) {
                reject("E3 无法上传图层");
                return true;
            }
            stage.drawQuad(tex, view.x, view.y, player.width * view.scale,
                           player.height * view.scale, 0xffffffff, false);
            stage.deleteTexture(tex);
        }
        if (hidden || player.text.empty())
            return true;
        if (player.alert) {
            stage.drawColorRect(180, 254, 920, 212, 0xe022182c);
            label(player.text, 200, 310, 28, 880, white, true);
            return true;
        }
        if (!player.msgMove)
            return true;
        auto &l = player.layers.at(player.msgLayer);
        auto pose = l.at(float(elapsed * .06));
        Pose letters;
        if (!player.msgMove->sample({}, float(elapsed * .06), letters))
            return true;
        float x = pose.x.value + l.n, y = pose.y.value + l.m;
        auto tint = letters.tint();
        unsigned color = (tint & 0xff00ff00u) | ((tint & 255) << 16) | ((tint >> 16) & 255);
        if ((color >> 24) > 0)
            label(player.text.substr(0, shown()), view.x + x * view.scale, view.y + y * view.scale,
                  player.msgMove->size * view.scale, (player.width - x - l.n) * view.scale, color);
        return true;
    }
    int onStop(ocha_session, ocha_event) {
        canvas = {};
        stop();
        return 0;
    }
};
} // namespace e3
