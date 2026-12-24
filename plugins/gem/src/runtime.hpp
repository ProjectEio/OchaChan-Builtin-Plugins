#pragma once
#include "player.hpp"
#include "runtime/reader.hpp"
namespace gem {
struct Display : ocha::playback::Stage {
    void scene(const Game &arc,const Player &p,const Shot &before,float progress,
               u64 elapsed=0,u64 previousTime=0){
        struct Frame {
            ocha::playback::Scene scene;
            float width, height;
        };
        Frame frame{p.scene.project(elapsed,p.width,p.height),p.width,p.height};
        auto previous=before.project(previousTime,p.width,p.height);
        ocha::playback::Stage::scene(arc,frame,previous,progress,elapsed,previousTime);
    }
};
using BaseReader = ocha::playback::Reader<Player, Game, struct Runtime, ocha::playback::Saves,
                                         ocha::playback::Sound, Display>;
struct Runtime : BaseReader {
    Runtime() : BaseReader("gem") {}
    unique_ptr<Movie> movie;
    array<u32, 6> events{};
    array<bool, 6> intro{};
    bool complete = false;
    u32 lastPage = 0;
    void clearTracks() {
        events = {};
        intro = {};
        movie.reset();
        lock_guard<mutex> hold(sound.lock);
        for (auto &track : sound.tracks)
            track.reset();
        sound.currentMusic.clear();
    }
    static string sibling(ocha_session h, const string &dir, const char *leaf) {
        auto paths = ocha_list_files(h, leaf);
        char rel[1025];
        string result;
        while (ocha_next_path(&paths, rel, sizeof(rel)) > 0) {
            if (!ocha_valid_path(rel) || lower(string(rel)) != lower(dir + leaf))
                continue;
            if (!result.empty())
                return {};
            result = rel;
        }
        return result;
    }
    int onParse(ocha_session h) {
        stop();
        movie.reset();
        events = {};
        intro = {};
        lastPage = 0;
        complete = false;
        entry = ocha_get(h, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        const string path = string(ocha_data_dir(h)) + "/";
        auto dir = entry.substr(0, entry.rfind('/') + 1);
        auto modern = sibling(h, dir, "scene.db6");
        auto classic = sibling(h, dir, "scene.db");
        if (entry != modern && entry != classic && !hasAxrHeader((path + entry).c_str()))
            return ocha_index_only(h, "GEM 资源包结构不完整或版本不支持");
        if (modern.empty() && classic.empty())
            return ocha_index_only(h, "已读取 GEM AXRe 文件头，缺少唯一的场景库 scene.db6 或 scene.db");
        if (!modern.empty() && !classic.empty())
            return ocha_index_only(h, "GEM 需要同目录唯一的场景库 scene.db6 或 scene.db");
        bool legacy = !classic.empty();
        entry = legacy ? classic : modern;
        auto cfg = sibling(h, dir, legacy ? "system.db" : "system.db3");
        if (cfg.empty())
            return ocha_index_only(h, legacy ? "GEM 缺少唯一的 system.db" : "GEM 缺少唯一的 system.db3");
        if (!arc.database(path + cfg, true) || !arc.database(path + entry, false))
            return ocha_index_only(h, arc.error.c_str());
        if (legacy != (arc.version == 100))
            return ocha_index_only(h, "GEM 场景库与系统库版本不匹配");
        for (auto ext : {".png", ".bmp", ".jpg", ".jpeg", ".wav", ".ogg", ".mpg", ".mpeg"}) {
            auto names = ocha_list_files(h, ext);
            char rel[1025];
            while (ocha_next_path(&names, rel, sizeof(rel)) > 0) {
                string name = rel;
                if (!ocha_valid_path(rel) || !name.starts_with(dir))
                    continue;
                auto local = name.substr(dir.size());
                if (!arc.add(local, path + name))
                    return ocha_index_only(h, arc.error.c_str());
            }
        }
        if (!Player::verify(arc))
            return ocha_index_only(h, arc.error.c_str());
        title = arc.gameTitle.empty() ? ocha_get(h, OCHA_FIELD_TITLE) : arc.gameTitle;
        ocha_set(h, OCHA_FIELD_RUNTIME, legacy ? "GEM scene.db" : "GEM scene.db6");
        if (!arc.gameTitle.empty())
            ocha_set(h, OCHA_FIELD_TITLE, title.c_str());
        return OCHA_READY;
    }
    void failure(const char *s) {
        message(s);
        clearTracks();
        titleScreen();
    }
    bool track(int bus, const string &name, bool loop) {
        unique_ptr<Track> t;
        if (!name.empty()) {
            t = make_unique<Track>(sound.lib);
            if (!t->open(arc, name, loop))
                return false;
        }
        lock_guard<mutex> hold(sound.lock);
        sound.tracks[bus].swap(t);
        return true;
    }
    void onPage() {
        complete = false;
        if (player.ended || !player.error.empty()) {
            clearTracks();
            lastPage = 0;
            return;
        }
        bool restoring = lastPage + 1 != player.mark.page || !lastPage;
        if (restoring)
            clearTracks();
        lastPage = player.mark.page;
        if (movie) {
            movie.reset();
            if (!track(5, {}, false))
                return;
        }
        for (int i = 0; i < int(events.size()); ++i) {
            auto &src = player.audio[i];
            if (i != 1 && src.event == events[i])
                continue;
            events[i] = src.event;
            intro[i] = !src.loop.empty() && src.loop != src.intro;
            if (!track(i, src.intro, !src.loop.empty() && src.loop == src.intro)) {
                failure("GEM 声音播放失败");
                return;
            }
        }
        if (player.page == Page::Movie) {
            movie = make_unique<Movie>();
            if (!movie->open(arc.files.at(player.film))) {
                failure("GEM 影片无法打开");
                return;
            }
            if (movie->audio) {
                auto t = make_unique<Track>(sound.lib);
                if (!movie->pcm(*t)) {
                    failure("GEM 电影音轨无法读取");
                    return;
                }
                lock_guard<mutex> hold(sound.lock);
                sound.tracks[5] = std::move(t);
            }
        }
    }
    bool updateAudio(bool &playing) {
        array<float, 3> gain{1, 1, 1};
        for (int i = 0; i < int(events.size()); ++i) {
            if (!events[i])
                continue;
            auto &src = player.audio[i];
            auto at = player.now + elapsed;
            if (src.stopping && at >= src.changed + src.fade) {
                if (!track(i, {}, false))
                    return false;
                intro[i] = false;
                events[i] = 0;
                src = {};
                continue;
            }
            if (intro[i]) {
                bool silent;
                {
                    lock_guard<mutex> hold(sound.lock);
                    silent = !sound.tracks[i];
                }
                if (silent) {
                    intro[i] = false;
                    if (!track(i, src.loop, true))
                        return false;
                }
            }
            gain[min(i, 2)] = src.level(at) * .01f;
            playing |= intro[i] || at < src.changed + src.fade;
        }
        lock_guard<mutex> hold(sound.lock);
        for (unsigned i = 0; i < gain.size(); ++i)
            sound.volume[i] = gain[i] * saves.volume[i] / 5.f;
        return true;
    }
    bool extraAction(int action) {
        if (action == OCHA_ACT_QLOAD)
            lastPage = 0;
        if (reading() && !hidden && !automatic &&
            action == OCHA_ACT_CONFIRM && player.page == Page::Text && !complete &&
            elapsed < player.layout.end) {
            complete = true;
            return true;
        }
        return false;
    }
    bool customFrame(float, bool &playing) {
        if (inBackground || !reading())
            return false;
        if (!updateAudio(playing)) {
            failure("GEM 音频循环段无法解码");
            return false;
        }
        if (player.delay && elapsed >= player.delay)
            next();
        playing |= player.delay > 0 || player.scene.moving(elapsed) ||
                   (player.page == Page::Text && !complete && elapsed < player.layout.end);
        return false;
    }

    bool customScreen() {
        if (!reading() || player.page == Page::Choice)
            return false;
        if (movie) {
            if (stage.ready) {
                int frame = min(int(elapsed * movie->fps / 1000),
                                int(round(player.delay * movie->fps / 1000)) - 1);
                if (frame >= 0 && movie->frame(unsigned(frame), true)) {
                    auto &image = movie->image;
                    unsigned tex = stage.uploadTexture(image.rgba.data(), image.w, image.h);
                    float ratio = float(image.w) / image.h, w = min(1280.f, 720 * ratio),
                          h = w / ratio;
                    stage.drawQuad(tex, (1280 - w) / 2, (720 - h) / 2, w, h, 0xffffffff, false);
                    stage.deleteTexture(tex);
                }
            }
            return true;
        }
        if (stage.ready)
            stage.scene(arc, player, previous, fade, u64(elapsed), u64(previousTime));
        if (hidden || player.page != Page::Text || !player.visible)
            return true;
        stage.drawColorRect(0, 487, 1280, 233, 0xe5151529);
        auto &t = player.layout;
        size_t count = complete ? t.plain.size() : t.at(elapsed);
        if (!player.speaker.empty())
            label(player.speaker, 66, 499, 25, 1148, accent);
        float y = player.speaker.empty() ? 516.f : 550.f;
        auto size = t.plain.size() > 300 ? 22.f : 27.f;
        label(t.plain.substr(0, count), 66, y, size, 1148, white);
        for (const auto &ruby : t.ruby) {
            if (ruby.offset >= count)
                continue;
            int x = 0, line = 0;
            for (size_t i = 0; i < ruby.offset;) {
                auto n = rune(string_view(t.plain).substr(i));
                if (!n)
                    break;
                if (t.plain[i] == '\n') {
                    ++line;
                    x = 0;
                } else {
                    x += n == 1 ? 1 : 2;
                    if (x * size / 2 > 1148) {
                        ++line;
                        x = n == 1 ? 1 : 2;
                    }
                }
                i += n;
            }
            label(ruby.glyph, 66 + x * size / 2 + size * ruby.fraction / 200.f,
                  y + line * size * 1.22f - size * .45f, size * .45f, size, accent);
        }
        return true;
    }
    int onStop(ocha_session, ocha_event) {
        movie.reset();
        events = {};
        intro = {};
        lastPage = 0;
        stop();
        return 0;
    }
};
} // namespace gem
