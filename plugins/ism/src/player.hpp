#pragma once
#include "playback.hpp"

namespace ism {
struct Channel : Track {
    using Track::Track;
    unique_ptr<Track> next;
    bool mix(float *out, int length, float gain) {
        if (!next)
            return Track::mix(out, length, gain);
        if (started)
            return next->mix(out, length, gain);
        for (int i = 0; i < length; ++i) {
            if (Track::mix(out + i * 2, 1, gain))
                continue;
            started = true;
            return next->mix(out + i * 2, length - i, gain);
        }
        return true;
    }
    bool started = false;
};
struct Mixer : SoundMixer<7, Channel> {
    bool apply(const Program &p, int i, const Cue &cue, bool restore) {
        unique_ptr<Channel> track;
        bool reset = cue.changed || restore;
        if (reset && !cue.stem.empty()) {
            track = make_unique<Channel>(lib);
            if (!track->open(p, cue.stem, cue.repeat))
                return false;
            track->group = i == 3 ? 0 : i == 2 ? 1 : 2;
            if (!cue.queue.empty()) {
                track->next = make_unique<Track>(lib);
                if (!track->next->open(p, cue.queue, true))
                    return false;
            }
        }
        lock_guard<mutex> guard(lock);
        if (reset)
            tracks[i].swap(track);
        if (tracks[i])
            tracks[i]->level = cue.gain;
        return true;
    }
};
struct Display : Stage {
    Image frame;
    u32 bitmap = 0;
    bool updating = false;
    void clear() {
        if (bitmap && makeCurrent())
            deleteTexture(bitmap);
        bitmap = 0;
        frame = {};
        updating = false;
        Stage::clear();
    }
    void compose(Player &p, u64 time, float left, float top, float scale) {
        if (!ready)
            return;
        bool active = p.animated(time);
        if (p.dirty || !bitmap || updating || active) {
            p.render(frame, time);
            if (bitmap)
                deleteTexture(bitmap);
            bitmap = uploadTexture(frame.rgba.data(), frame.w, frame.h);
            updating = active;
        }
        if (bitmap)
            drawQuad(bitmap, left, top, p.width * scale, p.height * scale, 0xffffffff, false);
    }
};
struct Runtime : Reader<Player, Program, Runtime, Storage, Mixer, Display> {
    Runtime() : Reader("ism") {}
    bool pendingRelease = false, pendingKey = false;
    bool pressedFrame = false, keyFrame = false;
    float scale() const { return min(1280.f / player.width, 720.f / player.height); }
    float left() const { return (1280 - player.width * scale()) / 2; }
    float top() const { return (720 - player.height * scale()) / 2; }
    bool running() const { return !inBackground && reading() && player.timer; }
    int onParse(ocha_session env) {
        pendingRelease = pendingKey = pressedFrame = keyFrame = false;
        if (!beginParse(env, entry))
            return OCHA_API_ERROR;
        const string path = ocha_data_dir(env);
        if (!arc.install(env, path, entry) || !Player::validate(arc))
            return ocha_index_only(env, arc.issue.c_str());
        return ready(env, "ISM SCRIPT");
    }
    void playPageAudio() {
        if (player.restored) {
            elapsed = player.mark.offset;
            pressedFrame = keyFrame = false;
            pendingRelease = player.input.button != 0;
            pendingKey = player.input.key != 0;
        }
        for (int i = 1; i <= 6; ++i)
            if (!sound.apply(arc, i, player.audio[i], player.restored))
                message("ISM 声音无法解码");
    }
    bool transientPage() const { return player.timer != 0; }
    void extraButtons(vector<Button> &items) const {
        if (reading() && player.timer)
            items.clear();
    }
    bool extraAction(int action) const {
        return inBackground || (running() && (action == OCHA_ACT_CONFIRM || action == OCHA_ACT_AUTO ||
                                        action == OCHA_ACT_SKIP));
    }
    bool customFrame(float, bool &playing) {
        if (!running())
            return false;
        for (int frame = 0; frame < 16 && running() && elapsed >= player.timer; ++frame) {
            auto extra = elapsed - player.timer;
            next();
            if (atTitle)
                break;
            elapsed = extra;
            pressedFrame = keyFrame = false;
            if (pendingRelease)
                player.input.button = 0;
            if (pendingKey)
                player.input.key = 0;
            pendingRelease = pendingKey = false;
        }
        if (running())
            player.mark.offset = min(u32(elapsed), player.timer - 1);
        playing |= running();
        return false;
    }
    bool customScreen() {
        if (!reading())
            return false;
        if (player.visible())
            stage.compose(player, player.ticks + u64(elapsed), left(), top(), scale());
        if (!hidden && !player.text.empty())
            dialogue();
        return true;
    }
    int onPause(ocha_session h, ocha_event e) {
        clearInput();
        return Reader::onPause(h, e);
    }
    void clearInput() {
        player.input.button = player.input.key = 0;
        pendingRelease = pendingKey = pressedFrame = keyFrame = false;
    }
    int onCancel(ocha_session h, ocha_event e) {
        clearInput();
        return Reader::onCancel(h, e);
    }
    int onTimer(ocha_session h, ocha_event e) {
        return player.timer ? 0 : Reader::onTimer(h, e);
    }
    int onInput(ocha_session h, ocha_event e) {
        if (running()) {
            int key = 0;
            switch (e->action) {
            case OCHA_ACT_CONFIRM:
                key = 32;
                break;
            case OCHA_ACT_UP:
                key = 38;
                break;
            case OCHA_ACT_DOWN:
                key = 40;
                break;
            case OCHA_ACT_LEFT:
                key = 37;
                break;
            case OCHA_ACT_RIGHT:
                key = 39;
                break;
            case OCHA_ACT_SKIP:
                key = 17;
                break;
            default:
                break;
            }
            if (key) {
                if (e->phase == OCHA_PHASE_UP) {
                    if (keyFrame)
                        pendingKey = true;
                    else
                        player.input.key = 0;
                } else {
                    player.input.key = key;
                    keyFrame = true;
                    pendingKey = false;
                }
                return 0;
            }
        }
        return Reader::onInput(h, e);
    }
    bool locate(ocha_event e) {
        float x = (e->x - left()) / scale(), y = (e->y - top()) / scale();
        if (!(x >= 0 && x < player.width && y >= 0 && y < player.height))
            return false;
        player.input.x = int(x);
        player.input.y = int(y);
        return true;
    }
    int onDown(ocha_session h, ocha_event e) {
        if (!running())
            return Reader::onDown(h, e);
        if (locate(e)) {
            player.input.button = 1;
            pressedFrame = true;
            pendingRelease = false;
        }
        return 0;
    }
    int onTouch(ocha_session h, ocha_event e) {
        if (!running())
            return Reader::onTouch(h, e);
        if (locate(e) && pressedFrame)
            pendingRelease = true;
        else
            player.input.button = 0;
        return 0;
    }
};
} // namespace ism
