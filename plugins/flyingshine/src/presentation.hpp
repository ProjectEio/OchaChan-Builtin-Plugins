#pragma once
#include "dsf.hpp"

namespace flyingshine {

// These are the logical layers, independent of presentation in the last frame.
// GL changes the loaded image. GS stages its visibility. GI and GO display the
// new composition. CIN queues positions until the corresponding CR.
struct Presentation {
    static constexpr int width = 640, height = 480;
    Scene scene;
    map<int, Sprite> layers;
    map<int, array<int, 4>> moves;
    unsigned timer = 0, rate = 0;
    int mode = 0, box = 0, fontSize = 17;
    bool skippable = true;
    Window window = Window::Novel;
    string movie;
    struct Cue {
        string key;
        bool loop = false, dirty = false;
        int count = 1, fade = 0;
    };
    // BGM, voice, four one-shot channels and the ambient channel.
    array<Cue, 7> tracks;
    void resetFrame() {
        scene.fadeMs = scene.motionMs = scene.shakeMs = 0;
        scene.shakeX = scene.shakeY = 0;
        scene.entrances.clear();
        scene.tracks.clear();
        timer = 0;
        skippable = true;
        movie.clear();
        for (auto &c : tracks)
            c.dirty = false;
    }
    void close() {
        window = Window::Closed;
        scene.setBackground("");
        // WCLOSE detaches the drawing surface while GL slots stay loaded.
        moves.clear();
        rate = 0;
        mode = box = 0;
        fontSize = 17;
    }
    void sound(const Instruction &ins) {
        int bus = ins.a == 0 ? 1 : ins.a == 1 ? 0 : ins.a == 2 ? 2 : 6;
        auto set = [&](int index, Cue cue) {
            cue.dirty = true;
            tracks[index] = std::move(cue);
            if (index == 0)
                scene.music = tracks[index].key;
            if (index == 1)
                scene.voice = tracks[index].key;
        };
        if (ins.op == Op::Stop) {
            int last = ins.a == 2 ? 5 : bus;
            for (int n = bus; n <= last; ++n)
                if (ins.name.empty() || tracks[n].key == ins.name) {
                    Cue stop;
                    stop.fade = ins.name.empty() ? ins.b : 0;
                    set(n, std::move(stop));
                }
            return;
        }
        bool loop = ins.a > 0 && ins.b == 0;
        if (ins.a == 2) {
            auto free = std::find_if(tracks.begin() + 2, tracks.begin() + 6,
                                     [](auto &c) { return !c.dirty && !c.loop; });
            if (free != tracks.begin() + 6)
                bus = int(free - tracks.begin());
        }
        set(bus, {ins.name, loop, true, max(1, ins.b), ins.c});
    }
    void silenceVoice() {
        if (!scene.voice.empty()) {
            tracks[1] = {"", false, true};
            scene.voice.clear();
        }
    }
    bool visible(int index, bool display) {
        if (!display) {
            scene.remove(index);
            return true;
        }
        auto it = layers.find(index);
        if (it == layers.end() || it->second.file.empty())
            return false;
        scene.sprites[index] = it->second;
        return true;
    }
    bool graphic(const Instruction &ins) {
        switch (ins.op) {
        case Op::Graphic: {
            if (ins.b) {
                scene.remove(ins.a);
                layers.erase(ins.a);
                return true;
            }
            auto &sprite = layers[ins.a];
            if (ins.name.empty())
                return !sprite.file.empty();
            sprite.file = ins.name;
            sprite.offsetX = 160.f / 1.5f;
            if (scene.sprites.contains(ins.a))
                scene.sprites[ins.a] = sprite;
            return true;
        }
        case Op::Position: {
            auto &sprite = layers[ins.a];
            sprite.x = float(ins.b);
            sprite.y = float(ins.c);
            if (scene.sprites.contains(ins.a))
                scene.sprites[ins.a] = sprite;
            return true;
        }
        case Op::Visible:
            return visible(ins.a, ins.b != 0);
        case Op::Show:
        case Op::Hide: {
            if (!visible(ins.a, ins.op == Op::Show))
                return false;
            if (ins.b) {
                scene.fadeMs = int(timer = ins.b == 1 ? 250 : 400);
            }
            return true;
        }
        case Op::Frame:
            if (ins.a)
                rate = unsigned(ins.a);
            if (!rate)
                return false;
            timer = max(1u, 1000u * rate / 60u);
            return true;
        case Op::Transition: {
            rate = 0;
            // Original SEF families have independent speed arguments.
            static constexpr unsigned durations[] = {240,  420,  620,  800,  1000,
                                                     1400, 1700, 2000, 2400, 2800};
            if (ins.a == 0)
                return true;
            timer = durations[ins.b];
            if (ins.a == 99 || ins.a == 100 || ins.a == 101) {
                scene.shakeMs = int(timer);
                scene.shakeX = ins.a == 100 ? 0.f : 9.f;
                scene.shakeY = ins.a == 99 ? 0.f : 7.f;
            } else
                scene.fadeMs = int(timer);
            return true;
        }
        case Op::Move:
            if (moves.contains(ins.a))
                return false;
            moves.emplace(ins.a, array<int, 4>{ins.b, ins.c, ins.d, ins.e});
            return true;
        case Op::Run: {
            if (moves.empty())
                return false;
            static constexpr unsigned durations[] = {280, 500, 800, 1200, 1800};
            timer = durations[ins.a];
            for (auto &[i, xy] : moves) {
                // An entrance can start from a loaded, hidden layer.
                if (!visible(i, true))
                    return false;
                auto it = scene.sprites.find(i);
                it->second.x = float(xy[0]);
                it->second.y = float(xy[1]);
                auto to = it->second;
                to.x = float(xy[2]);
                to.y = float(xy[3]);
                if (!scene.animate(i, to, int(timer), true))
                    return false;
                layers[i] = std::move(to);
            }
            moves.clear();
            return true;
        }
        default:
            return false;
        }
    }
};
} // namespace flyingshine
