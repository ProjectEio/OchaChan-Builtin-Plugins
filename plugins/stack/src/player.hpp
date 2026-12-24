#pragma once
#include "timeline.hpp"
#include "runtime/inputs.hpp"
namespace film {
struct Position {
    u32 id = 0, frame = 0, hold = 0;
};
struct Runtime {
    Timeline movie;
    Position now;
    double fraction = 0;
    bool suspended = false;
    Stage stage;
    Sound sound;
    ocha_session host = nullptr;
    array<const Cue *, 3> last{};
    ~Runtime() { stop(); }
    void stop() {
        if (host) {
            sound.stop(host);
            stage.clear();
            host = nullptr;
        }
        last = {};
    }
    int onParse(ocha_session env) {
        stop();
        movie = {};
        string entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        if (!lower(entry).ends_with(".ors"))
            return ocha_index_only(env, "Stack 需要独立的 FILMEngine ORS 时间线");
        auto dir = entry.substr(0, entry.rfind('/') + 1);
        auto p = lower(dir).find("/script/");
        if (p != string::npos)
            dir.resize(p + 1);
        string data = ocha_data_dir(env);
        for (auto suffix : {".ors", ".bmp", ".png", ".wav"}) {
            auto list = ocha_list_files(env, suffix);
            char file[1025];
            while (ocha_next_path(&list, file, sizeof(file)) > 0) {
                string item = file;
                if (item == entry || !item.starts_with(dir) || !ocha_valid_path(file))
                    continue;
                if (string_view(suffix) == ".ors")
                    return ocha_index_only(env, "多条 ORS 需要独立的路线控制程序");
                auto key = resourceName(item.substr(dir.size()));
                auto full = data + "/" + item;
                auto n = fileSize(full);
                if (movie.files.contains(key))
                    return ocha_index_only(env, "ORS 资源重名");
                if (n && n <= 32u << 20)
                    movie.put(key, {full, 0, u32(n)});
            }
        }
        auto full = data + "/" + entry;
        auto n = fileSize(full);
        if (!n || n > 4u << 20 || !movie.parse(Entry{full, 0, u32(n)}.read()))
            return ocha_index_only(env, movie.reason.empty() ? "ORS 时间区间、编码或结束标记无效"
                                                             : movie.reason.c_str());
        ocha_set(env, OCHA_FIELD_RUNTIME, "Stack FILMEngine ORS");
        return OCHA_READY;
    }
    bool running() const { return !suspended && !now.hold && now.frame < movie.end; }
    void sync(int bus, Timeline::Lane lane, bool seek) {
        auto cue = movie.at(lane, now.frame);
        if (!seek && cue == last[bus])
            return;
        last[bus] = cue;
        unique_ptr<Track> track;
        if (cue) {
            track = make_unique<Track>(sound.lib);
            if (!track->open(movie, cue->value, bus == 0) || !track->refill()) {
                lock_guard<mutex> guard(sound.lock);
                sound.tracks[bus].reset();
                ocha_notify(host, OCHA_NOTICE_MESSAGE, "ORS 音频资源无法读取");
                return;
            }
            auto offset = u64(now.frame - cue->first) * track->rate / 24;
            if (bus == 0)
                offset %= track->frames;
            if (offset >= track->frames)
                track.reset();
            else
                track->cursor = double(offset);
        }
        lock_guard<mutex> guard(sound.lock);
        sound.tracks[bus].swap(track);
    }
    int draw(bool seek = false) {
        sync(0, Timeline::Music, seek);
        sync(1, Timeline::Voice, seek);
        sync(2, Timeline::SoundEffect, seek);
        sound.pause(!running());
        sound.update(host, stage.ready);
        auto text = movie.at(Timeline::Lines, now.frame);
        if (stage.ready && stage.beginFrame()) {
            stage.drawColorRect(0, 0, 1280, 720, 0xff000000);
            if (auto bg = movie.at(Timeline::Background, now.frame))
                stage.picture(movie, bg->value);
            if (auto f = movie.at(Timeline::Fade, now.frame)) {
                float t = float(now.frame - f->first) / float(f->last - f->first);
                auto alpha = u32(lroundf((f->in ? 1 - t : t) * 255));
                stage.drawColorRect(0, 0, 1280, 720, (alpha << 24) | (f->white ? 0xffffff : 0));
            }
            if (text)
                stage.drawColorRect(0, 510, 1280, 210, 0xa5000000);
            stage.endFrame();
        }
        if (text)
            ocha_draw_text(host, 0, 60, 542, 29, 1160, 0xffffffff, text->value.c_str());
        if (now.frame == movie.end)
            ocha_draw_text(host, 1, 640, 360, 30, 640, 0xffffffff, "本段结束");
        return ocha_request_frames(host, running());
    }
    int onStart(ocha_session env, ocha_event) {
        stop();
        now = {movie.fingerprint, 0, 0};
        fraction = 0;
        suspended = false;
        host = env;
        ocha::runtime::navigationInputs(env);
        ocha_ui(env, {ocha_button(OCHA_ACT_CONFIRM, "播放或暂停"),
                      ocha_button(OCHA_ACT_LEFT, "上一句"), ocha_button(OCHA_ACT_RIGHT, "下一句"),
                      ocha_button(OCHA_ACT_QSAVE, "快存"), ocha_button(OCHA_ACT_QLOAD, "快读")});
        sound.start(env);
        if (ocha_window(env) &&
            !stage.attachWindow(ocha_window(env), ocha_view_width(env), ocha_view_height(env)))
            return -1;
        return draw(true);
    }
    int onSurface(ocha_session, ocha_event e) {
        if (!e->window || e->window != stage.window)
            stage.clear();
        if (e->window && !stage.attachWindow(e->window, e->width, e->height))
            return -1;
        return draw();
    }
    int onFrame(ocha_session, ocha_event e) {
        if (running() && e->dt > 0) {
            fraction += 24. * min(.25f, e->dt);
            auto delta = u32(fraction);
            fraction -= delta;
            now.frame = min(movie.end, now.frame + delta);
        }
        return draw();
    }
    int act(int action) {
        if (suspended)
            return 0;
        bool seek = false;
        if (action == OCHA_ACT_CONFIRM) {
            if (now.frame == movie.end) {
                now.frame = now.hold = 0;
                seek = true;
            } else
                now.hold ^= 1;
        } else if (action == OCHA_ACT_RIGHT || action == OCHA_ACT_LEFT) {
            auto &lines = movie.lanes[Timeline::Lines];
            u32 at = action == OCHA_ACT_RIGHT ? movie.end : 0;
            for (auto &line : lines) {
                if (action == OCHA_ACT_RIGHT && line.first > now.frame) {
                    at = line.first;
                    break;
                }
                if (action == OCHA_ACT_LEFT && line.first < now.frame)
                    at = line.first;
            }
            now.frame = at;
            seek = true;
        } else if (action == OCHA_ACT_QSAVE) {
            bool ok = ocha::runtime::writeSaveFile(ocha_save_dir(host), "stack", &now, sizeof(now));
            ocha_notify(host, OCHA_NOTICE_MESSAGE, ok ? "已保存时间点" : "保存失败");
        } else if (action == OCHA_ACT_QLOAD) {
            Position p;
            if (ocha::runtime::loadSaveFile(ocha_save_dir(host), "stack", &p, sizeof(p)) &&
                p.id == movie.fingerprint && p.frame <= movie.end && p.hold <= 1) {
                now = p;
                seek = true;
            } else
                ocha_notify(host, OCHA_NOTICE_MESSAGE, "无可用时间点");
        }
        if (seek)
            fraction = 0;
        return draw(seek);
    }
    int onInput(ocha_session, ocha_event e) {
        return e->phase == OCHA_PHASE_UP ? act(e->action) : 0;
    }
    int onTouch(ocha_session, ocha_event e) {
        return act(e->x < 320 ? OCHA_ACT_LEFT : e->x > 960 ? OCHA_ACT_RIGHT : OCHA_ACT_CONFIRM);
    }
    int onPause(ocha_session, ocha_event) {
        suspended = true;
        return draw();
    }
    int onResume(ocha_session, ocha_event) {
        suspended = false;
        return draw();
    }
    int onStop(ocha_session env, ocha_event) {
        stop();
        return ocha_request_frames(env, false);
    }
};
} // namespace film
