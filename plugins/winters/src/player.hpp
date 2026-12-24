#pragma once
#include "progress.hpp"

namespace winters {
using Base = Reader<Player, Program, struct Runtime, Storage, SoundMixer<7>>;
struct Runtime : Base {
    Runtime() : Base("winters") {}
    enum Control { Gallery = 300, GalleryClose, Prev, Next, EntryButton = 310 };
    vector<unsigned> chapters;
    bool browsing = false;
    size_t offset = 0;
    unique_ptr<Movie> movie;

    int onParse(ocha_session env) {
        if (!beginParse(env, entry))
            return OCHA_API_ERROR;
        const string path = ocha_data_dir(env);
        browsing = false;
        movie.reset();
        chapters.clear();
        auto dir = entry.substr(0, entry.rfind('/') + 1);
        auto leaf = lower(entry.substr(dir.size()));
        if (leaf != "scr.ifp" && leaf != "script.dat")
            return ocha_index_only(env, "Winters 资源包需要同目录的主脚本");
        auto install = path + "/";
        auto reject = [&] {
            return ocha_index_only(env, arc.error.empty() ? "Winters 脚本或媒体格式无效"
                                                          : arc.error.c_str());
        };
        if (!arc.scripts(install + entry))
            return reject();
        set<string> listed;
        for (const char *ext : {".ifp", ".dat", ".cfp", ".ogg", ".wav", ".png", ".bmp", ".jpg",
                                ".jpeg", ".mpg", ".mpeg"}) {
            auto list = ocha_list_files(env, ext);
            char rel[1025];
            while (ocha_next_path(&list, rel, sizeof(rel)) > 0) {
                string file = rel;
                if (!ocha_valid_path(rel) || !file.starts_with(dir) || file == entry)
                    continue;
                auto relative = lower(file.substr(dir.size()));
                auto full = install + file;
                auto base = relative.substr(relative.rfind('/') + 1);
                auto direct = base.size() == relative.size();
                if (direct && base == leaf)
                    return ocha_index_only(env, "Winters 主脚本重名");
                if (!listed.insert(relative).second || listed.size() > 200000)
                    return ocha_index_only(env, "Winters 文件名重复或资源太多");
                if (base.ends_with(".ifp")) {
                    if (direct && leaf == "scr.ifp" && !arc.art(full))
                        return reject();
                } else if (base.ends_with(".dat")) {
                    if (direct && leaf == "script.dat" && base == "graphic.dat" &&
                        !arc.resources(full, false))
                        return reject();
                } else if (base.ends_with(".cfp")) {
                    if (leaf == "script.dat" && !arc.resources(full, true))
                        return reject();
                } else {
                    auto length = fileSize(full);
                    if (length > UINT32_MAX || !arc.file(base, {full, 0, u32(length)}))
                        return reject();
                }
            }
        }
        if (!arc.prepare())
            return reject();
        return ready(env, arc.unit.capybara ? "Winters CAPYBARA ISD 001" : "Winters IAGS ISD 02");
    }
    int onStart(ocha_session env, ocha_event event) {
        auto result = Base::onStart(env, event);
        if (!result) {
            arc.profile = unpackValues(arc, saves.global);
            if (saves.locked)
                message("存档无法验证，已保护原文件");
        }
        return result;
    }
    bool prepareBookmark() { return !player.mark.chapter && !saves.locked; }
    void onPage() {
        if (player.update(arc)) {
            saves.global = packValues(arc, arc.profile);
            if (player.ended && !saves.locked)
                persist();
        }
    }
    void playPageAudio() {
        movie.reset();
        sound.play(arc, 6, {});
        sound.play(arc, 0, player.scene.music);
        sound.play(arc, 1, player.scene.voice);
        for (int i = 0; i < 4; ++i) {
            auto &fx = player.effects[i];
            if (fx.dirty)
                sound.play(arc, 2 + i, fx.key, fx.loop);
        }
        if (player.film.empty())
            return;
        auto clip = make_unique<Movie>();
        if (!clip->open(arc.movies.at(player.film).source)) {
            message("影片读取失败");
            titleScreen();
            return;
        }
        if (clip->sound) {
            auto stream = make_unique<Track>(sound.lib);
            if (!clip->audio(*stream)) {
                message("影片声音读取失败");
                titleScreen();
                return;
            }
            lock_guard<mutex> lock(sound.lock);
            sound.tracks[6] = std::move(stream);
        }
        movie = std::move(clip);
    }
    static constexpr size_t pageSize = 12;
    void extraButtons(vector<Button> &items) const {
        if (!atTitle || panel != Panel::None)
            return;
        if (!browsing) {
            if (any_of(arc.gallery.begin(), arc.gallery.end(),
                       [&](auto v) { return arc.unlocked(v.first); }))
                items.push_back({Gallery, "场景回看", 578, 434, 306, 56});
            return;
        }
        items.clear();
        for (size_t i = 0; i < pageSize && offset + i < chapters.size(); ++i)
            items.push_back({int(EntryButton + i), "场景 " + to_string(chapters[offset + i]),
                             176.f + float(i % 3) * 316, 130.f + float(i / 3) * 99, 290, 76});
        if (offset)
            items.push_back({Prev, "上一页", 175, 567, 240, 56});
        items.push_back({GalleryClose, "返回标题", 517, 567, 246, 56});
        if (offset + pageSize < chapters.size())
            items.push_back({Next, "下一页", 865, 567, 240, 56});
    }
    bool extraAction(int action) {
        if (!atTitle) {
            if ((action == OCHA_ACT_SAVE || action == OCHA_ACT_QSAVE) &&
                (saves.locked || player.mark.chapter)) {
                message(saves.locked ? "存档已保护" : "回看中不能保存");
                return true;
            }
            return action == OCHA_ACT_CONFIRM && !player.allowAdvance && player.timer > 0 &&
                   panel == Panel::None && !hidden && !automatic;
        }
        if (panel != Panel::None)
            return false;
        if (action == OCHA_ACT_CONFIRM) {
            auto items = buttons();
            if (size_t(focus) >= items.size())
                return true;
            action = items[focus].command;
        }
        if (!browsing && action == Gallery) {
            chapters.clear();
            for (auto [id, flag] : arc.gallery)
                if (arc.unlocked(id))
                    chapters.push_back(id);
            browsing = !chapters.empty();
            offset = focus = 0;
            return true;
        }
        if (!browsing)
            return false;
        if (action == OCHA_ACT_BACK || action == GalleryClose)
            browsing = false;
        else if (action == Prev && offset)
            offset -= pageSize;
        else if (action == Next && offset + pageSize < chapters.size())
            offset += pageSize;
        else if (action >= EntryButton && size_t(action - EntryButton) < pageSize &&
                 offset + size_t(action - EntryButton) < chapters.size()) {
            Mark start{1};
            start.chapter = chapters[offset + size_t(action - EntryButton)];
            browsing = false;
            open(start, true);
        } else
            return action != OCHA_ACT_LEFT && action != OCHA_ACT_RIGHT && action != OCHA_ACT_UP &&
                   action != OCHA_ACT_DOWN;
        focus = 0;
        return true;
    }
    bool customFrame(float, bool &playing) {
        if (atTitle) {
            movie.reset();
            return false;
        }
        if (inBackground || panel != Panel::None)
            return false;
        if (player.timer && elapsed >= player.timer)
            next();
        playing |= !atTitle && player.timer > 0;
        return false;
    }
    bool customScreen() {
        if (panel != Panel::None)
            return false;
        if (atTitle) {
            if (!browsing)
                return false;
            stage.drawColorRect(0, 0, 1280, 720, 0xff171927);
            label("场景回看", 455, 44, 35, 370, white, true);
            return true;
        }
        if (movie) {
            if (stage.ready) {
                auto total = arc.movies.at(player.film).frames;
                auto frame = min(total - 1, unsigned(elapsed * movie->rate / 1000));
                if (!movie->seek(frame)) {
                    message("影片解码失败");
                    titleScreen();
                    return true;
                }
                auto &im = movie->frame;
                auto tex = stage.uploadTexture(im.rgba.data(), im.w, im.h);
                float scale = min(1280.f / im.w, 720.f / im.h);
                float w = im.w * scale, h = im.h * scale;
                stage.drawColorRect(0, 0, 1280, 720, 0xff000000);
                stage.drawQuad(tex, (1280 - w) / 2, (720 - h) / 2, w, h, 0xffffffff, false);
                stage.deleteTexture(tex);
            }
            return true;
        }
        if (!player.choices.empty() || !player.text.empty())
            return false;
        if (stage.ready)
            stage.scene(arc, player, previous, fade, u64(elapsed), u64(previousTime));
        return true;
    }
    int onTimer(ocha_session env, ocha_event event) {
        if (player.keyWait || player.timer)
            return 0;
        return Base::onTimer(env, event);
    }
};
} // namespace winters
