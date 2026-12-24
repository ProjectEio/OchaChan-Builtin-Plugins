#pragma once
#include "assets.hpp"

namespace giga {
struct Presentation : Values {
    static constexpr int width = 1280, height = 720;
    const Script *program = nullptr;
    Scene scene;
    struct Figure {
        int slot = 0;
        float x = 0, y = 0;
        vector<string> layers;
    };
    map<string, Figure> cast;
    map<string, vector<string>> faces;
    string forming, face;
    bool faceSync = true;
    int nextSlot = 0;
    u32 timer = 0, flashIn = 0, flashOut = 0, color = 0xffffff;
    bool shown = false;
    string speaker, actor, track;
    array<string, 4> effects;
    array<bool, 4> changed{};
    array<int, 6> audioFade{};
    array<u32, 4> effectTime{};
    bool number(const Arguments &a, size_t i, int &out, int low = 0, int high = 60000,
                int initial = 0) {
        if (i >= a.size() || a[i].empty()) {
            out = initial;
            return true;
        }
        Int n;
        if (!value(*program, a[i], n) || n < low || n > high)
            return false;
        out = int(n);
        return true;
    }
    static bool stringAt(const Arguments &a, size_t i, string &key) {
        key.clear();
        return i >= a.size() || a[i].empty() || stringParam(a[i], key);
    }
    bool wait(u32 ms) {
        timer = ms;
        shown = ms > 0;
        return true;
    }
    void clearCast() {
        for (auto &[name, fig] : cast)
            for (size_t j = 0; j < fig.layers.size(); ++j)
                scene.remove(fig.slot + int(j));
        cast.clear();
        nextSlot = 0;
    }
    bool background(u32 pc, const Arguments &a, bool event) {
        string key, effect;
        int duration = 0, x = 0, y = 0;
        if (a.empty() || a.size() > (event ? 3u : 5u) || !stringAt(a, 0, key) || key.empty())
            return false;
        if (event && a.size() == 2 && a[1].size() == 1 && a[1].front().isString()) {
            if (!stringAt(a, 1, effect))
                return false;
        } else if (!number(a, 1, duration) || !stringAt(a, 2, effect) ||
                   !number(a, 3, x, -8192, 8192) || !number(a, 4, y, -8192, 8192))
            return false;
        if (!program->graphic(pc, key))
            return false;
        // A transition must be represented by the renderer or explicitly rejected.
        if (!effect.empty() && effect != "fade")
            return program->report(pc, "未支持的背景转场 " + effect);
        if (event)
            clearCast();
        scene.remove(-1);
        scene.background.clear();
        if (x || y) {
            auto &s = scene.sprites[-1];
            s.file = key;
            s.x = float(x);
            s.y = float(y);
            s.z = -1;
        } else
            scene.background = key;
        scene.fadeMs = duration;
        return true;
    }
    bool beginStand(const Arguments &a) {
        int x = 0, y = 0, ms = 0;
        if (a.empty() || a.size() > 5 || !forming.empty() || !stringAt(a, 0, forming) ||
            forming.empty() || !number(a, 1, x, -8192, 8192) || !number(a, 2, y, -8192, 8192) ||
            (a.size() > 3 && !a[3].empty()) || !number(a, 4, ms))
            return false;
        if (!cast.contains(forming)) {
            if (cast.size() >= 32)
                return false;
            cast[forming].slot = nextSlot;
            nextSlot += 8;
        }
        auto &item = cast[forming];
        for (size_t i = 0; i < item.layers.size(); ++i)
            scene.remove(item.slot + int(i));
        item.layers.clear();
        item.x = width * .5f + x;
        item.y = height * .5f + y;
        scene.fadeMs = max(scene.fadeMs, ms);
        return true;
    }
    bool layer(u32 pc, string name) {
        if (forming.empty() || name.empty())
            return false;
        auto &item = cast.at(forming);
        if (item.layers.size() >= 8 || !program->graphic(pc, name))
            return false;
        auto &s = scene.sprites[item.slot + int(item.layers.size())];
        item.layers.push_back(name);
        s.file = name;
        s.x = item.x;
        s.y = item.y;
        s.anchorX = .5f;
        s.anchorY = .5f;
        return true;
    }
    bool moveActor(const Arguments &a) {
        string name;
        int x, y, ms, linear;
        if (a.size() < 4 || a.size() > 5 || !stringAt(a, 0, name) || !cast.contains(name) ||
            !number(a, 1, x, -8192, 8192) || !number(a, 2, y, -8192, 8192) ||
            !number(a, 3, ms, 0, 10000) || !number(a, 4, linear, 0, 1))
            return false;
        auto &item = cast.at(name);
        item.x = width * .5f + x;
        item.y = height * .5f + y;
        for (size_t i = 0; i < item.layers.size(); ++i) {
            auto slot = item.slot + int(i);
            auto s = scene.sprites.at(slot);
            s.x = item.x;
            s.y = item.y;
            if (!ms)
                scene.sprites[slot] = s;
            else if (!scene.animate(slot, s, ms, linear != 0))
                return false;
        }
        return true;
    }
    bool portrait(u32 pc, const Arguments &a) {
        if (a.empty()) {
            faces.clear();
            face.clear();
            return true;
        }
        string name;
        if (a.size() < 2 || a.size() > 3 || !stringAt(a, 0, name) || name.empty())
            return false;
        auto &parts = faces[name];
        parts.clear();
        for (size_t i = 1; i < a.size(); ++i) {
            string asset;
            if (!stringAt(a, i, asset) || asset.empty() || !program->graphic(pc, asset))
                return false;
            parts.push_back(asset);
        }
        face = name;
        return true;
    }
    bool audio(u32 pc, const Arguments &a, Action op, View row) {
        string key;
        int duration, mode;
        if (a.size() > 3 || !stringAt(a, 0, key) || !number(a, 1, duration) ||
            !number(a, 2, mode, 0, 0))
            return false;
        if (!key.empty() && !program->sound(pc, key))
            return false;
        if (op == Action::Music) {
            scene.music = key;
            audioFade[0] = duration;
        } else if (op == Action::Voice) {
            scene.voice = key;
            audioFade[1] = duration;
        } else {
            auto channel = program->function(row[commandIndex(row)]);
            if (channel == "se" && key.empty()) {
                changed.fill(true);
                effects.fill({});
                effectTime.fill(0);
                fill(audioFade.begin() + 2, audioFade.end(), duration);
                return true;
            }
            int index = channel == "se" ? 0 : channel.back() - '0';
            if (index < 0 || index > 3)
                return false;
            effects[index] = key;
            changed[index] = true;
            audioFade[2 + index] = duration;
            effectTime[index] = key.empty() ? 0 : program->durations.at(key);
        }
        return true;
    }

    bool media(u32 pc, Action op, const Arguments &a, View row) {
        using enum Action;
        int x = 0, y = 0, ms = 0;
        switch (op) {
        case Music:
        case Effect:
        case Voice:
            return audio(pc, a, op, row);
        case SoundWait:
            if (!a.empty())
                return false;
            ms = int(*max_element(effectTime.begin(), effectTime.end()));
            return wait(ms);
        case Wait:
            if (a.empty() || a.size() > 2 || a.front().empty() || !number(a, 0, ms, 0, 3600000) ||
                !number(a, 1, x, 0, 0))
                return false;
            return wait(ms);
        case Click:
            if (a.size() > 1 || !number(a, 0, x, 0, 1))
                return false;
            shown = true;
            return true;
        case Background:
        case Event:
            return background(pc, a, op == Event);
        case Clear:
            if (!a.empty())
                return false;
            clearCast();
            scene.setBackground({});
            scene.clearColor = 0xff000000;
            faces.clear();
            face.clear();
            return true;
        case Color:
            if (a.size() > 1 || !number(a, 0, x, 0, 0xffffff))
                return false;
            scene.clearColor = 0xff000000u | x;
            return true;
        case Stand:
            return beginStand(a);
        case EndStand:
            if (forming.empty() || cast.at(forming).layers.empty())
                return false;
            forming.clear();
            return true;
        case ClearAll:
            if (a.size() > 1 || !number(a, 0, ms))
                return false;
            clearCast();
            scene.fadeMs = max(scene.fadeMs, ms);
            return true;
        case Move:
            return moveActor(a);
        case Face:
            return portrait(pc, a);
        case FaceSync:
            if (a.size() != 1 || !number(a, 0, x, 0, 1))
                return false;
            faceSync = x != 0;
            return true;
        case Shake:
            if (a.size() != 3 || !number(a, 0, ms) || !number(a, 1, x, 0, 4096) ||
                !number(a, 2, y, 0, 4096))
                return false;
            scene.shakeMs = ms;
            scene.shakeX = float(x);
            scene.shakeY = float(y);
            return true;
        case StopShake:
            if (!a.empty())
                return false;
            scene.shakeMs = 0;
            return true;
        case Flash:
            if (a.size() < 2 || a.size() > 3 || !number(a, 0, x) || !number(a, 1, y) ||
                !number(a, 2, ms, 0, 0xffffff, 0xffffff))
                return false;
            flashIn = u32(x);
            flashOut = u32(y);
            color = u32(ms);
            return true;
        case FlashWait:
            if (a.size() > 1 || !number(a, 0, x, 0, 1))
                return false;
            return wait(flashIn + flashOut);
        case Show:
        case Hide:
        case ClearText:
            if (!a.empty())
                return false;
            messageVisible = op == Show;
            return true;
        default:
            return false;
        }
    }
    bool messageVisible = true;
    void resetPage() {
        for (auto &duration : effectTime)
            duration = duration > timer ? duration - timer : 0;
        timer = flashIn = flashOut = 0;
        shown = false;
        changed.fill(false);
        audioFade.fill(0);
        scene.voice.clear();
        scene.fadeMs = scene.motionMs = scene.shakeMs = 0;
        scene.tracks.clear();
        scene.entrances.clear();
    }
};
} // namespace giga
