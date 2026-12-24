#pragma once
#include "canvas.hpp"
#include "runtime/reader.hpp"
namespace kscript {
using BaseReader = Reader<Player, Archive, struct Runtime>;
struct Runtime : BaseReader {
    Runtime() : BaseReader("kscript") {}
    Canvas canvas;
    array<unsigned, 6> events{};
    unsigned last = 0;
    int onParse(ocha_session h) {
        stop();
        canvas = {};
        events = {};
        last = 0;
        const string path = string(ocha_data_dir(h)) + "/";
        entry = ocha_get(h, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        auto dir = entry.substr(0, entry.rfind('/') + 1);
        set<string> names{entry};
        auto list = ocha_list_files(h, ".kpc");
        char rel[1025];
        while (ocha_next_path(&list, rel, sizeof(rel)) > 0) {
            string name = rel;
            if (!ocha_valid_path(rel) || name.substr(0, name.rfind('/') + 1) != dir)
                continue;
            names.insert(name);
        }
        if (names.size() > 128)
            return ocha_index_only(h, "KScript 数据包数量超过限制");
        for (auto &name : names)
            if (!arc.mount(path + name))
                return ocha_index_only(h, arc.error.c_str());
        if (!arc.files.contains("script.snr"))
            return ocha_index_only(h, ("KScript SCRPACK1 目录共 " + to_string(arc.files.size()) +
                                       " 个条目，缺少 script.snr")
                                          .c_str());
        if (!arc.loadScript() || !Player::verify(arc))
            return ocha_index_only(h, arc.error.c_str());
        title = ocha_get(h, OCHA_FIELD_TITLE);
        ocha_set(h, OCHA_FIELD_RUNTIME, "KScript SCRPACK1 / SNR");
        return OCHA_READY;
    }
    void reset() {
        last = 0;
        events = {};
        canvas.snapshots.clear();
        lock_guard<mutex> hold(sound.lock);
        for (auto &t : sound.tracks)
            t.reset();
        sound.currentMusic.clear();
    }
    void onPage() {
        if (!last || player.mark.page != last + 1 || player.ended || !player.error.empty())
            reset();
        if (player.ended || !player.error.empty())
            return;
        last = player.mark.page;
        for (unsigned i = 0; i < events.size(); i++) {
            auto &state = player.tracks[i];
            if (i != 1 && state.event == events[i])
                continue;
            events[i] = state.event;
            unique_ptr<Track> track;
            if (!state.file.empty()) {
                track = make_unique<Track>(sound.lib);
                if (!track->open(arc, state.file.substr(0, state.file.size() - 4), state.loop)) {
                    reset();
                    titleScreen();
                    message("KScript 无法播放 Ogg 声音");
                    return;
                }
            }
            lock_guard<mutex> hold(sound.lock);
            sound.tracks[i].swap(track);
        }
    }
    bool extraAction(int action) {
        if (action == OCHA_ACT_QLOAD || action == Resume || action == NewGame ||
            (panel == Panel::Load && action >= Slot && action <= Slot + 4))
            last = 0;
        if (reading() && player.page == Page::Choice &&
            size_t(focus) < player.areas.size()) {
            int dir = action == OCHA_ACT_UP      ? 0
                      : action == OCHA_ACT_DOWN  ? 1
                      : action == OCHA_ACT_LEFT  ? 2
                      : action == OCHA_ACT_RIGHT ? 3
                                                 : -1;
            auto nav = player.navigation.find(player.areas[focus]);
            if (dir >= 0 && nav != player.navigation.end()) {
                int id = nav->second[dir];
                auto dst = find(player.areas.begin(), player.areas.end(), id);
                if (dst != player.areas.end())
                    focus = int(dst - player.areas.begin());
                return true;
            }
        }
        return false;
    }
    bool customFrame(float, bool &playing) {
        if (inBackground || !reading())
            return false;
        if (player.delay && elapsed >= player.delay)
            next();
        if (atTitle)
            return false;
        playing |= player.delay || elapsed < player.animation();
        for (auto &[key, l] : player.layers) {
            if (l.visible && !l.file.empty() && arc.images.at(l.file).timeline.size() > 1)
                playing = true;
            if (l.visible && !l.clip.empty() && arc.animations.at(l.clip).cycle)
                playing = true;
        }
        lock_guard<mutex> hold(sound.lock);
        for (unsigned i = 0; i < events.size(); i++) {
            auto &t = sound.tracks[i];
            auto fade = player.tracks[i].fade;
            if (!t || !fade)
                continue;
            t->level = max(0.f, 1 - float(elapsed) / fade);
            if (!t->level)
                t.reset();
            else
                playing = true;
        }
        return false;
    }
    bool customScreen() {
        if (!reading())
            return false;
        if (stage.ready) {
            if (!canvas.render(player, elapsed)) {
                reset();
                titleScreen();
                message("KScript 图层合成失败");
                return true;
            }
            auto t = stage.uploadTexture(canvas.output.data(), 800, 600);
            if (!t) {
                reset();
                titleScreen();
                message("KScript 贴图失败");
                return true;
            }
            stage.drawQuad(t, 160, 0, 960, 720, 0xffffffff, false);
            stage.deleteTexture(t);
        }
        if (!hidden && player.window && !player.text.empty() && player.page == Page::Dialogue) {
            stage.drawColorRect(160, 508, 960, 153, 0xd620192f);
            label(player.text, 187, 522, player.text.size() > 230 ? 21 : 26, 900);
        }
        return true;
    }
    int onTouch(ocha_session h, ocha_event e) {
        if (reading() && !hidden && player.page == Page::Choice) {
            pressed = 0;
            int id = player.hit(e->x, e->y);
            if (id >= 0)
                next(id);
            return 0;
        }
        return BaseReader::onTouch(h, e);
    }
    int onStop(ocha_session, ocha_event) {
        canvas = {};
        stop();
        return 0;
    }
};
} // namespace kscript
