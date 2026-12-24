#pragma once
#include "install.hpp"
#include "display.hpp"
namespace xuse {
struct Cue : Track {
    using Track::Track;
    u32 samples = 0, position = 0;
    float initial = 1;
    bool leaving = false;
    float envelope() const {
        if (!samples)
            return 1;
        float t = float(position) / samples;
        return leaving ? initial * (1 - t) : t;
    }
    bool mix(float *output, int count, float gain) {
        if (!samples)
            return Track::mix(output, count, gain);
        while (count && position < samples) {
            int n = min(count, int(min(48u, samples - position)));
            if (!Track::mix(output, n, envelope() * gain))
                return false;
            position += n;
            count -= n;
            output += 2 * n;
        }
        if (position < samples)
            return true;
        if (leaving)
            return false;
        samples = position = 0;
        return !count || Track::mix(output, count, gain);
    }
};
struct Mixer : SoundMixer<6, Cue> {
    bool apply(const Library &game, int group, const string &file, int ms, float level,
               bool repeat) {
        if (!group && currentMusic == file)
            return true;
        unique_ptr<Cue> playing;
        if (!file.empty()) {
            playing = make_unique<Cue>(lib);
            if (!playing->open(game, file, repeat))
                return false;
            playing->samples = u32(ms) * 48;
            playing->level = level;
            playing->group = group;
        }
        if (!group)
            currentMusic = file;
        lock_guard<mutex> guard(lock);
        auto &channel = tracks[group], &leaving = tracks[3 + group];
        leaving.reset();
        if (ms > 0 && channel) {
            leaving = std::move(channel);
            leaving->initial = leaving->envelope();
            leaving->leaving = true;
            leaving->position = 0;
            leaving->samples = u32(ms) * 48;
        }
        channel.swap(playing);
        return true;
    }
};
struct Runtime : Reader<Player, Library, Runtime, Saves, Mixer, Display> {
    Runtime() : Reader("xuse") {}
    int onParse(ocha_session env) {
        if (!beginParse(env, entry))
            return OCHA_API_ERROR;
        string path = ocha_data_dir(env);
        Installation setup{arc, path, env};
        auto result = setup.load(entry);
        if (result != OCHA_READY)
            return result;
        return ready(env, arc.modules.empty() ? "Xuse CD" : "Xuse SMK / NORI");
    }
    bool transientPage() const { return player.timer != 0; }
    void playPageAudio() {
        if (!sound.apply(arc, 0, player.scene.music, player.ramps[0], player.gain[0], true) ||
            !sound.apply(arc, 1, player.scene.voice, 0, 1, false) ||
            ((player.scene.stopEffect || !player.scene.effect.empty()) &&
             !sound.apply(arc, 2, player.scene.effect, player.ramps[2], player.gain[2],
                          player.repeatEffect)))
            message("Xuse 声音读取失败");
    }
    int onTimer(ocha_session h, ocha_event e) { return player.timer ? 0 : Reader::onTimer(h, e); }
    bool extraAction(int key) const {
        if (inBackground)
            return true;
        return reading() && player.timer &&
               (key == OCHA_ACT_AUTO || key == OCHA_ACT_SKIP ||
                (key == OCHA_ACT_CONFIRM && !player.skippable));
    }
    void extraButtons(vector<Button> &buttons) const {
        if (reading() && player.timer)
            buttons.clear();
    }
    void onPage() {
        if (!player.issue.empty())
            message(player.issue.c_str());
    }
    bool customFrame(float, bool &playing) {
        if (inBackground || !reading())
            return false;
        for (int i = 0; i < 24 && reading() && player.timer && elapsed >= player.timer; ++i) {
            auto rest = elapsed - player.timer;
            next();
            elapsed = rest;
        }
        playing |= reading() && player.timer;
        return false;
    }
    void beforeSwap() {
        if (!stage.failure.empty()) {
            message(stage.failure.c_str());
            stage.failure.clear();
            titleScreen();
        }
    }
    bool customScreen() {
        if (!reading() || !player.choices.empty() || !player.part)
            return false;
        auto pane = arc.pictures.color.find(Pictures::key("window", 1));
        bool show = !hidden && player.window && !player.text.empty();
        if (show && pane == arc.pictures.color.end())
            return false;
        if (stage.ready)
            stage.scene(arc, player, previous, fade, u64(elapsed), u64(previousTime));
        if (!show)
            return true;
        auto &img = pane->second;
        float scale = min(1280.f / player.width, 720.f / player.height);
        float w = img.w * scale, h = img.h * scale;
        float x = (1280 - w) * .5f, y = 720 - h - 60;
        if (stage.ready)
            stage.picture(arc, pane->first, x, y, w, h);
        auto &text = player.text;
        auto split = text.find('\n');
        bool named = text.starts_with("【") && split != string::npos;
        if (named) {
            auto name = arc.pictures.color.find(Pictures::key("window", 0));
            if (name != arc.pictures.color.end()) {
                auto height = scale * name->second.h;
                if (stage.ready)
                    stage.picture(arc, name->first, x, y - height, scale * name->second.w, height);
                label(text.substr(0, split), x + 20, y - height + 8, 25,
                      scale * name->second.w - 40, accent);
            } else
                label(text.substr(0, split), x + 20, y - 36, 25, w - 40, accent);
        }
        label(named ? text.substr(split + 1) : text, x + 22, y + 16, 24, w - 44);
        return true;
    }
    void extraDisplay() {
        if (!reading() || hidden || player.notes.empty())
            return;
        string line;
        for (auto &s : player.notes) {
            if (!line.empty())
                line += "　";
            line += s;
        }
        label(line, 72, 458, 20, 1136);
    }
};
} // namespace xuse
