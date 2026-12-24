#pragma once
#include "canvas.hpp"
#include "runtime/reader.hpp"

namespace den {
using Base = Reader<Player, Program, struct Runtime, Saves, SoundMixer<19>>;
struct Runtime : Base {
    Runtime() : Base("den") {}
    Canvas canvas;
    array<unsigned, 19> changes{};
    array<bool, 2> speaking{};
    unsigned page = 0;
    bool shown = false;
    int onParse(ocha_session env) {
        stop();
        canvas = {};
        changes = {};
        speaking = {};
        page = 0;
        shown = false;
        entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry.c_str()))
            return OCHA_API_ERROR;
        const string path = string(ocha_data_dir(env)) + "/";
        auto dir = entry.substr(0, entry.rfind('/') + 1);
        ocha::pack::MountedPack first;
        if (!ocha::pack::mountArchive<ocha::pack::mountDen>((path + entry).c_str(), first))
            return ocha_index_only(env, "DenSDK 资源包结构不完整或版本不支持");
        auto items = ocha_list_files(env, ".dat");
        char item[1025];
        map<string, string> paths;
        while (ocha_next_path(&items, item, sizeof(item)) > 0) {
            string f = item;
            if (!ocha_valid_path(item) || f.substr(0, f.rfind('/') + 1) != dir)
                continue;
            auto key = lower(f.substr(dir.size()));
            char head[4];
            bool packed = ocha::runtime::readFileAt((path + f).c_str(), 0, head, 4) == 4 &&
                          (!memcmp(head, "DAF1", 4) || !memcmp(head, "DAF2", 4));
            if (!packed) {
                if (key == "script.dat")
                    return ocha_index_only(env, "DenSDK script.dat 资源包结构不完整");
                continue;
            }
            if (!paths.emplace(key, f).second || paths.size() > 128)
                return ocha_index_only(env, "DenSDK 数据包重名或过多");
        }
        if (!paths.contains("script.dat"))
            return ocha_index_only(env, ("DenSDK 目录共 " + to_string(first.entries.size()) +
                                         " 个条目，缺少同目录 script.dat")
                                            .c_str());
        for (auto &[k, name] : paths)
            if (!arc.mount(k, path + name))
                return ocha_index_only(env, arc.error.c_str());
        if (!arc.compile() || !Player::verify(arc))
            return ocha_index_only(env, arc.error.c_str());
        cover.clear();
        for (auto &[key, e] : arc.files)
            if (key.starts_with("system/tittle/") && key.ends_with(".bmp")) {
                if (!cover.empty()) {
                    cover.clear();
                    break;
                }
                cover = key;
            }
        title = ocha_get(env, OCHA_FIELD_TITLE);
        string report = "DenSDK / DAF " + to_string(arc.units.size()) + " 个剧本";
        if (!arc.unavailable.empty())
            report += "，" + to_string(arc.unavailable.size()) + " 个版本选项缺少语音";
        ocha_set(env, OCHA_FIELD_RUNTIME, report.c_str());
        return OCHA_READY;
    }
    void resetAudio() {
        lock_guard<mutex> guard(sound.lock);
        for (auto &t : sound.tracks)
            t.reset();
        sound.currentMusic.clear();
        speaking = {};
        changes = {};
        page = 0;
    }
    void reject(const string &why) {
        resetAudio();
        titleScreen();
        message(why.c_str());
    }
    void onPage() {
        shown = false;
        if (player.ended || !player.error.empty()) {
            resetAudio();
            return;
        }
        if (!page || page + 1 != player.mark.page)
            resetAudio();
        page = player.mark.page;
        for (size_t i = 0; i < changes.size(); ++i) {
            auto &c = player.buses[i];
            // Reader clears its dialogue channel at a page boundary.
            if (changes[i] == c.serial && i != 1)
                continue;
            changes[i] = c.serial;
            unique_ptr<Track> track;
            if (!c.key.empty()) {
                track = make_unique<Track>(sound.lib);
                if (!arc.openTrack(*track, c.key, c.plays))
                    return reject("DenSDK 音频无法解码 " + c.key);
                track->group = !i ? 0 : i <= 2 ? 1 : 2;
                track->level = c.volume.get(0);
                if (track->ogg) {
                    auto start = u32(u64(track->rate) * c.start / 1000);
                    track->loopStart = u32(u64(track->rate) * c.repeat / 1000);
                    if (!track->skipFrames(start))
                        return reject("DenSDK 音乐起始点无效");
                }
            }
            lock_guard<mutex> guard(sound.lock);
            sound.tracks[i].swap(track);
        }
    }
    size_t reveal() const {
        const auto &text = player.text;
        if (shown || !player.speed || automatic == 2)
            return text.size();
        auto speed = player.speed < 0 ? 24 : player.speed;
        size_t left = 1 + size_t(elapsed / speed);
        for (size_t i = 0; i < text.size(); ++i)
            if ((u8(text[i]) & 192) != 128 && !left--)
                return i;
        return text.size();
    }
    bool extraAction(int cmd) {
        if (cmd == OCHA_ACT_QLOAD || cmd == NewGame || cmd == Resume ||
            (panel == Panel::Load && cmd >= Slot && cmd < Slot + 5))
            page = 0;
        if (reading() && !hidden && !automatic) {
            if (cmd == OCHA_ACT_CONFIRM && player.choices.empty() &&
                reveal() < player.text.size()) {
                shown = true;
                return true;
            }
            int pick = cmd == OCHA_ACT_CONFIRM ? focus : cmd >= Option ? cmd - Option : -1;
            if (pick >= 0 && size_t(pick) < player.choices.size()) {
                auto detail = player.unavailable(pick);
                if (!detail.empty()) {
                    message(detail.c_str());
                    return true;
                }
            }
        }
        return false;
    }
    bool customFrame(float, bool &playing) {
        if (inBackground || !reading())
            return false;
        if (player.delay && elapsed * .06 >= player.delay)
            next();
        if (atTitle)
            return false;
        float ticks = float(elapsed * .06);
        playing |= player.delay || ticks < player.duration() || reveal() < player.text.size();
        auto &camera = player.view.camera;
        playing |= camera.period || camera.distort.get(ticks) != 0;
        for (auto &[i, l] : player.view.layers)
            if (l.visible && l.running &&
                (l.effect || (l.frames && ticks + l.age < l.frames->size()) ||
                 (l.picture && l.picture->actor && l.picture->eyes.present)))
                playing = true;
        lock_guard<mutex> guard(sound.lock);
        for (size_t i = 0; i < changes.size(); ++i) {
            auto &t = sound.tracks[i];
            if (!t)
                continue;
            auto &c = player.buses[i];
            t->level = clamp(c.volume.get(ticks), 0.f, 1.f);
            if (c.stop && ticks >= c.volume.ticks)
                t.reset();
        }
        for (int i = 0; i < 2; ++i) {
            speaking[i] = bool(sound.tracks[i + 1]);
            playing |= speaking[i];
        }
        return false;
    }

    // Measure the two widths specified by the script rather than multiplying
    // a UTF-8 byte count by the full-width font size.
    float spanWidth(string_view line, float scale) const {
        float w = 0;
        for (auto ch : line)
            if ((u8(ch) & 192) != 128)
                w += scale * (u8(ch) < 128 ? player.half : player.font);
        return w;
    }
    void dialogueBox() {
        auto visible = reveal();
        string_view body = player.text;
        float widest = 0;
        vector<pair<size_t, size_t>> lines;
        for (size_t p = 0; p < body.size();) {
            size_t end = body.find('\n', p);
            if (end == body.npos)
                end = body.size();
            lines.emplace_back(p, end);
            widest = max(widest, spanWidth(body.substr(p, end - p), 1.f));
            p = end + 1;
        }
        float scale = min({1.5f, 880.f / max(1.f, widest),
                           444.f / (max(size_t(1), lines.size()) * player.font * 1.55f)});
        float font = player.font * scale;
        float top = 632 - lines.size() * font * 1.55f;
        if (stage.ready && arc.files.contains("system/txtwin001.png"))
            stage.picture(arc, "system/txtwin001.png", 177, top - 43, 926, 696 - top);
        else
            stage.drawColorRect(177, top - 43, 926, 696 - top, 0xd0141226);
        if (!player.speaker.empty())
            label(player.speaker, 206, top - 36, 27, 864, accent);
        for (auto [p, end] : lines) {
            if (p >= visible)
                break;
            label(string(body.substr(p, min(visible, end) - p)), 205, top + font * .38f, font, 889);
            for (auto &mark : player.ruby) {
                if (mark.offset < p || mark.offset + mark.bytes > end ||
                    mark.offset + mark.bytes > visible)
                    continue;
                auto x = 205 + spanWidth(body.substr(p, mark.offset - p), scale);
                auto w = spanWidth(body.substr(mark.offset, mark.bytes), scale);
                auto rw = spanWidth(mark.reading, scale);
                label(mark.reading, x, top - font * .06f, font * min(.44f, w / max(rw, 1.f)), w,
                      white, true);
            }
            top += font * 1.55f;
        }
    }
    bool customScreen() {
        if (!reading())
            return false;
        if (stage.ready) {
            if (!canvas.render(player, float(elapsed * .06), speaking)) {
                reject("DenSDK 无法合成图层");
                return true;
            }
            auto texture = stage.uploadTexture(canvas.frame.data(), 640, 480);
            if (!texture) {
                reject("DenSDK 纹理上传失败");
                return true;
            }
            stage.drawQuad(texture, 160, 0, 960, 720, 0xffffffff, false);
            stage.deleteTexture(texture);
        }
        if (hidden)
            return true;
        if (!player.choices.empty())
            stage.drawColorRect(160, 0, 960, 720, 0x70080a10);
        else if (!player.text.empty())
            dialogueBox();
        return true;
    }
    int onStop(ocha_session, ocha_event) {
        stop();
        canvas = {};
        return 0;
    }
};
} // namespace den
