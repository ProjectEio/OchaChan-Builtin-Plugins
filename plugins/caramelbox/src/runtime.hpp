#pragma once
#include "canvas.hpp"
#include "runtime/reader.hpp"
namespace caramel {
using ReaderBase = Reader<Player, Program, struct Runtime, ReaderSaves<Record>>;
struct Runtime : ReaderBase {
    Runtime() : ReaderBase("caramelbox") {}
    Canvas canvas;
    array<unsigned, 6> generations{};
    unsigned lastPage = 0;
    bool queued = false;
    struct Cue {
        const Animation *source = nullptr;
        int time = -1;
    };
    map<int, Cue> cues;
    int onParse(ocha_session env) {
        stop();
        canvas = {};
        generations = {};
        lastPage = 0;
        queued = false;
        cues.clear();
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        const string path = string(ocha_data_dir(env)) + "/";
        string format;
        auto dir = entry.substr(0, entry.rfind('/') + 1);
        map<string, string> archives;
        for (auto ext : {".bin", ".dat", ".ar3", ".ac3"}) {
            auto list = ocha_list_files(env, ext);
            char item[1025];
            while (ocha_next_path(&list, item, sizeof(item)) > 0) {
                string rel = item;
                if (!ocha_valid_path(item) || rel.substr(0, rel.rfind('/') + 1) != dir)
                    continue;
                char magic[4];
                if (ocha::runtime::readFileAt((path + rel).c_str(), 0, magic, 4) != 4 ||
                    (memcmp(magic, "ARC4", 4) && memcmp(magic, "arc3", 4)))
                    continue;
                if (!archives.emplace(lower(rel), rel).second || archives.size() > 128)
                    return ocha_index_only(env, "Caramel BOX 数据包重名或过多");
            }
        }
        if (!archives.contains(lower(entry)))
            return ocha_index_only(env, "Caramel BOX 未列出入口");
        for (auto &[key, file] : archives)
            if (!arc.mount(path + file, key == lower(entry) ? &format : nullptr))
                return ocha_index_only(env, arc.error.c_str());
        if (!arc.compile() || !Player::verify(arc))
            return ocha_index_only(env, arc.error.c_str());
        title = ocha_get(env, OCHA_FIELD_TITLE);
        ocha_set(env, OCHA_FIELD_RUNTIME, (format + " / SCB 0x85").c_str());
        return OCHA_READY;
    }
    void silence() {
        lock_guard<mutex> lock(sound.lock);
        for (auto &t : sound.tracks)
            t.reset();
        sound.currentMusic.clear();
        generations = {};
        lastPage = 0;
        queued = false;
        cues.clear();
    }
    void reject(const string &text) {
        silence();
        titleScreen();
        message(text.c_str());
    }
    bool start(int id, const string &key, bool loop, float level) {
        unique_ptr<Track> track;
        if (!key.empty()) {
            track = make_unique<Track>(sound.lib);
            if (!track->open(arc, key, loop))
                return false;
            track->level = level;
        }
        lock_guard<mutex> lock(sound.lock);
        sound.tracks[id].swap(track);
        return true;
    }
    void onPage() {
        if (player.ended || !player.error.empty()) {
            silence();
            return;
        }
        if (!lastPage || lastPage + 1 != player.mark.page)
            silence();
        lastPage = player.mark.page;
        for (size_t i = 0; i < generations.size(); ++i) {
            auto &a = player.audio[i];
            if (generations[i] == a.change && i != 1)
                continue;
            if (!i)
                queued = false;
            generations[i] = a.change;
            if (!start(int(i), a.name, a.loop, a.gain.from))
                return reject("Caramel BOX 音频解码失败 " + a.name);
        }
        erase_if(cues, [&](auto &c) {
            return !player.view.layers.contains(c.first) || !player.view.layers.at(c.first).anim;
        });
    }
    bool frameCues() {
        for (auto &[slot, l] : player.view.layers) {
            if (!l.anim)
                continue;
            auto &state = cues[slot];
            int now = l.age + int(min(elapsed, 3600000.0));
            if (state.source != l.anim || now < state.time)
                state = {l.anim, -1};
            if (now == state.time)
                continue;
            int base = l.anim->loop ? now / l.anim->duration * l.anim->duration : 0;
            int frameTime = base;
            for (auto &f : l.anim->frames) {
                if (frameTime > now)
                    break;
                if (frameTime > state.time && !f.cue.empty()) {
                    auto key = f.cue.find_first_not_of("0123456789") == string::npos ? "se" + f.cue
                                                                                     : f.cue;
                    if (!arc.audio(key) || !start(5, key, false, 1))
                        return false;
                }
                frameTime += f.ms;
            }
            state.time = now;
        }
        return true;
    }
    bool extraAction(int cmd) {
        if (cmd == OCHA_ACT_QLOAD || cmd == Resume || cmd == NewGame ||
            (panel == Panel::Load && cmd >= Slot && cmd <= Slot + 4))
            lastPage = 0;
        return false;
    }
    bool customFrame(float, bool &playing) {
        if (inBackground || !reading())
            return false;
        if (player.delay && elapsed >= player.delay)
            next();
        if (atTitle)
            return false;
        player.dwell = int(min(elapsed, 262140.));
        bool advance = false;
        {
            lock_guard<mutex> lock(sound.lock);
            for (size_t i = 0; i < generations.size(); ++i) {
                auto &a = player.audio[i];
                auto &track = sound.tracks[i];
                if (!track)
                    continue;
                track->level = clamp(a.gain.sample(float(elapsed)), 0.f, 1.f);
                if (a.fade && elapsed >= a.gain.time)
                    track.reset();
            }
            if (!player.musicAfter.empty() && !queued) {
                if (!sound.tracks[0])
                    advance = true;
                else
                    playing = true;
            }
        }
        if (advance) {
            queued = true;
            if (!start(0, player.musicAfter, true, 1)) {
                reject("Caramel BOX 连续音乐无法解码");
                return false;
            }
        }
        if (!frameCues()) {
            reject("Caramel BOX 动画音效错误");
            return false;
        }
        playing |= player.delay || elapsed < player.duration();
        for (auto &[slot, l] : player.view.layers)
            playing |= l.anim && l.anim->loop;
        return false;
    }
    bool customScreen() {
        if (!reading())
            return false;
        if (stage.ready) {
            if (!canvas.render(player, float(elapsed), hidden)) {
                reject("Caramel BOX 无法合成画面");
                return true;
            }
            auto tex = stage.uploadTexture(canvas.frame.data(), 800, 600);
            if (!tex) {
                reject("Caramel BOX 纹理上传失败");
                return true;
            }
            stage.drawQuad(tex, 160, 0, 960, 720, 0xffffffff, false);
            stage.deleteTexture(tex);
        }
        if (hidden)
            return true;
        if (!player.choices.empty())
            stage.drawColorRect(160, 0, 960, 720, 0x70070612);
        else if (player.message && (!stage.ready || !arc.type.main.size)) {
            stage.drawColorRect(180, 446, 920, 215, 0xe0141627);
            if (!player.message->speaker.empty())
                label(player.message->speaker, 205, 455, 25, 870, accent);
            label(player.message->plain, 205, 491, 26, 870);
        }
        return true;
    }
    int onStop(ocha_session, ocha_event) {
        stop();
        canvas = {};
        return 0;
    }
};
} // namespace caramel
