#pragma once
#include "progress.hpp"
#include "media.hpp"
#include "mixer.hpp"

namespace flyingshine {
using Base = Reader<Player, Library, struct Runtime, Storage, Mixer>;
struct Runtime : Base {
    Runtime() : Base("flyingshine") {}
    unique_ptr<Film> film;
    int onParse(ocha_session env) {
        if (!beginParse(env, entry))
            return OCHA_API_ERROR;
        const string path = ocha_data_dir(env);
        film.reset();
        auto dir = entry.substr(0, entry.rfind('/') + 1);
        auto reject = [&] {
            return ocha_index_only(env, arc.error.empty() ? "Flying Shine 数据无法执行"
                                                          : arc.error.c_str());
        };
        for (auto ext : Library::extensions) {
            auto names = ocha_list_files(env, ext.data());
            char file[1025];
            while (ocha_next_path(&names, file, sizeof(file)) > 0) {
                string name = file;
                if (!ocha_valid_path(file) || name.substr(0, name.rfind('/') + 1) != dir)
                    continue;
                auto full = path + "/" + name;
                if (ext == ".pd") {
                    if (!arc.archive(full))
                        return reject();
                } else if (!arc.add(name.substr(dir.size()), full, 0, fileSize(full)))
                    return reject();
            }
        }
        if (!arc.find("start.dsf"))
            return ocha_index_only(env, "Flying Shine 缺少 START.DSF 入口");
        if (!arc.parse())
            return reject();
        Routes routes;
        if (!routes.inspect(arc))
            return ocha_index_only(env, ("DSF " + routes.error).c_str());
        Vorbis codec;
        if (any_of(arc.files.begin(), arc.files.end(),
                   [](auto &kv) { return kv.first.ends_with(".ogg"); }))
            codec.load(env);
        auto ok = arc.media(codec);
        if (codec.handle)
            ocha_lib_close(env, codec.handle);
        if (!ok)
            return reject();
        return ready(env, "Flying Shine DSF");
    }
    bool transientPage() const { return player.opening || player.timer || !player.movie.empty(); }
    bool prepareBookmark() { return !saves.locked && !player.opening; }
    void onPage() {
        if (!player.error.empty() || player.opening)
            return;
        if (player.sync(arc)) {
            saves.update(arc);
            if (player.ended && !saves.locked)
                persist();
        }
    }
    bool loadFilm() {
        auto &key = player.movie;
        auto clip = make_unique<Film>();
        auto input = arc.find(key);
        if (!input || !clip->load(*input))
            return false;
        auto info = arc.movies.at(key);
        if (!info.frames || info.fps != clip->info.fps)
            return false;
        if (clip->sound) {
            auto track = make_unique<Stream>(sound.lib);
            if (!clip->soundtrack(*track))
                return false;
            lock_guard<mutex> guard(sound.lock);
            sound.tracks[7] = std::move(track);
        }
        player.timer = unsigned(ceil(1000.0 * info.frames / info.fps));
        film = std::move(clip);
        return true;
    }
    void playPageAudio() {
        film.reset();
        sound.play(arc, 7, {});
        for (unsigned i = 0; i < player.tracks.size(); ++i) {
            if (!sound.cue(arc, int(i), player.tracks[i])) {
                message("DSF 音频读取失败");
                titleScreen();
                return;
            }
        }
        if (!player.movie.empty() && !loadFilm()) {
            message("DSF 影片读取失败");
            titleScreen();
        }
    }
    void openingPage() {
        previous = player.scene;
        previousTime = elapsed;
        elapsed = 0;
        stage.captured = false;
        if (!player.step()) {
            if (!player.title)
                message("DSF 启动流程中断");
            if (player.title && player.sync(arc)) {
                saves.update(arc);
                if (!saves.locked)
                    persist();
            }
            sound.clear();
            film.reset();
            titleScreen();
            return;
        }
        fade = player.scene.duration() ? 0.f : 1.f;
        present();
    }
    int onStart(ocha_session env, ocha_event event) {
        int result = Base::onStart(env, event);
        if (result)
            return result;
        if (!saves.install(arc))
            saves.locked = true;
        if (saves.locked)
            message("存档无效，已保护原文件");
        if (arc.title) {
            player = {};
            player.begin(arc, true);
            atTitle = false;
            openingPage();
        }
        return 0;
    }
    void extraButtons(vector<Button> &buttons) const {
        if (!reading())
            return;
        if (player.opening || !player.movie.empty()) {
            buttons.clear();
            return;
        }
        if (saves.locked)
            erase_if(buttons, [](auto &b) {
                return b.command == OCHA_ACT_QSAVE || b.command == OCHA_ACT_SAVE;
            });
    }
    bool extraAction(int action) {
        if (!reading())
            return false;
        if (player.opening) {
            if ((action == OCHA_ACT_CONFIRM || action == OCHA_ACT_BACK) && player.skippable)
                openingPage();
            return true;
        }
        if ((action == OCHA_ACT_QSAVE || action == OCHA_ACT_SAVE) && saves.locked) {
            message("原存档已保护");
            return true;
        }
        if (action == OCHA_ACT_CONFIRM && player.timer && !player.skippable && !automatic &&
            !hidden)
            return true;
        return false;
    }
    bool customFrame(float, bool &playing) {
        if (atTitle) {
            film.reset();
            return false;
        }
        if (inBackground || panel != Panel::None)
            return false;
        if (player.timer && elapsed >= player.timer) {
            if (player.opening)
                openingPage();
            else
                next();
        }
        playing |= !atTitle && player.timer > 0;
        return false;
    }
    // 640x480 uses 960 logical pixels at a 720-pixel output height.
    struct Screen {
        static constexpr float width = 1280.f / 1.5f, height = 480;
        const Scene &scene;
    };
    void showMovie() {
        auto count = arc.movies.at(player.movie).frames;
        auto index = min(count - 1, unsigned(elapsed * film->info.fps / 1000.0));
        if (!film->read(index)) {
            message("DSF 影片解码失败");
            titleScreen();
            return;
        }
        auto &im = film->frame;
        auto tex = stage.uploadTexture(im.rgba.data(), im.w, im.h);
        float scale = min(960.f / im.w, 720.f / im.h);
        float w = im.w * scale, h = im.h * scale;
        stage.drawColorRect(0, 0, 1280, 720, 0xff000000);
        stage.drawQuad(tex, (1280 - w) / 2, (720 - h) / 2, w, h, 0xffffffff, false);
        stage.deleteTexture(tex);
    }
    bool customScreen() {
        if (!reading())
            return false;
        if (film) {
            if (stage.ready)
                showMovie();
            return true;
        }
        if (stage.ready) {
            stage.scene(arc, Screen{player.scene}, previous, fade, u64(elapsed), u64(previousTime));
            stage.drawColorRect(0, 0, 160, 720, 0xff000000);
            stage.drawColorRect(1120, 0, 160, 720, 0xff000000);
        }
        if (hidden)
            return true;
        if (!player.choices.empty()) {
            stage.drawColorRect(160, 0, 960, 720, 0x74000000);
            if (!player.text.empty())
                label(player.text, 190, 44, 27, 900, white, true);
        } else if (!player.text.empty()) {
            bool full = player.box == 7 || player.mode == 1 || player.mode == 3 ||
                        count(player.text.begin(), player.text.end(), '\n') >= 4 ||
                        player.text.size() > 460;
            float size = clamp(float(player.fontSize) * 1.5f, 16.f, 56.f);
            if (full) {
                if (player.box != 7)
                    stage.drawColorRect(160, 0, 960, 720, 0x8e040406);
                label(player.text, 197, 45, size, 886);
            } else {
                if (player.box != 1)
                    stage.drawColorRect(172, 444, 936, 208, 0xb8101420);
                label(player.text, 196, 463, size, 888);
            }
        }
        return true;
    }
    int onTimer(ocha_session env, ocha_event e) {
        if (player.timer || player.opening)
            return 0;
        return Base::onTimer(env, e);
    }
};
} // namespace flyingshine
