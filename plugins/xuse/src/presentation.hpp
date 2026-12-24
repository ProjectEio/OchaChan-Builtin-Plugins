#pragma once
#include "machine.hpp"

namespace xuse {
struct Presentation : Machine {
    Scene scene;
    vector<Choice> choices;
    string text;
    vector<string> notes;
    int width = 800, height = 600;
    int fade = 0, timer = 0;
    bool composing = false, skippable = false;
    array<int, 3> ramps{};
    array<float, 3> gain{1.f, 1.f, 1.f};
    bool repeatEffect = false;
    bool sound(const string &group, int index, string &stem) {
        if (index < 0)
            return false;
        auto name = game->audio.find(group, u32(index));
        if (!name) {
            if (game->audio.indexed.contains(group))
                return error("KOTORi 声音编码不支持，编号 " + to_string(index));
            return error("缺少音频记录 " + group + to_string(index));
        }
        stem = *name;
        return true;
    }
    static bool duration(int n) { return n >= 0 && n <= 60000; }
    static bool opacity(int n) { return n >= 0 && n <= 256; }
    static bool coords(int x, int y) {
        return x >= -32768 && x <= 32767 && y >= -32768 && y <= 32767;
    }
    bool asset(const string &group, int n, string &target) {
        if (n < 0 || n > 999999)
            return false;
        auto folder = game->pictures.names.find(group);
        if (folder == game->pictures.names.end() || !folder->second.contains(u32(n))) {
            string reason =
                game->pictures.unavailable.contains(group) ? "尚不支持 GAF4 图像库 " : "缺少图像 ";
            return error(reason + group + to_string(n));
        }
        target = folder->second.at(u32(n));
        return true;
    }
    bool say() {
        auto &line = source->lines.at(at);
        if (line.spoken && line.voice) {
            auto id = line.voice % 100000;
            if (!id || !sound("bv", int(id - 1), scene.voice))
                return false;
        }
        text = line.text;
        notes = line.notes;
        window = true;
        return true;
    }
    bool audio(u32 kind) {
        int index, ms, level, repeat;
        switch (kind) {
        case 0x55:
            if (!numbers(index, ms, level) || !duration(ms) || !opacity(level))
                return false;
            ramps[0] = ms;
            gain[0] = level / 256.f;
            return sound("bm", index, scene.music);
        case 0x56:
            if (!numbers(index, ms) || index || !duration(ms))
                return false;
            scene.music.clear();
            ramps[0] = ms;
            return true;
        case 0x57: {
            int from;
            if (!numbers(from, index, ms) || !duration(ms))
                return false;
            if (!scene.music.empty() && from >= 0 && scene.music != Banks::key("bm", u32(from)))
                return false;
            ramps[0] = ms;
            gain[0] = 1;
            return sound("bm", index, scene.music);
        }
        case 0x59:
            if (!numbers(index, ms, level, repeat) || !duration(ms) || !opacity(level) ||
                u32(repeat) > 1)
                return false;
            ramps[2] = ms;
            gain[2] = level / 256.f;
            repeatEffect = repeat;
            return sound("k", index, scene.effect);
        case 0x5a:
            if (!numbers(index, ms) || !duration(ms))
                return false;
            scene.stopEffect = true;
            scene.effect.clear();
            ramps[2] = ms;
            repeatEffect = false;
            return true;
        default:
            return false;
        }
    }
    bool pause(int ms, int canSkip) {
        if (!duration(ms) || u32(canSkip) > 1)
            return false;
        timer = ms;
        skippable = canSkip;
        return true;
    }
    bool background(int slot, int id, int x, int y) {
        if (u32(slot) > 4 || !coords(x, y))
            return false;
        string key;
        if (!asset("bg", id, key))
            return false;
        if (!slot && !x && !y) {
            scene.background = key;
            scene.remove(-10);
            return true;
        }
        if (!slot)
            scene.background.clear();
        auto &sp = scene.sprites[slot - 10];
        sp = {};
        sp.file = key;
        sp.x = float(x);
        sp.y = float(y);
        return true;
    }
    static int layer(int bank, int id, int plane) {
        if (bank < 0 || bank > 5 || id < 0 || id > 255 || plane < 0 || plane > 15)
            return -1;
        return bank * 4096 + id * 16 + plane;
    }
    bool object(u32 kind) {
        int bank, id, z, ms, way, x, y, key;
        if (kind == 0x97) {
            int file;
            if (!numbers(ms, bank, id, file, z, x, y) || !duration(ms) || !coords(x, y) || id < 0 ||
                id > 255 || bank < 0 || bank > 5)
                return false;
            int slot = layer(bank, id, int(source->rows[at].a()));
            if (slot < 0 || scene.sprites.size() >= 512 || ms > 10000)
                return false;
            Sprite sp;
            if (!asset("bu", file, sp.file))
                return false;
            sp.x = float(x);
            sp.y = float(y);
            sp.anchorX = .5f;
            sp.anchorY = 1.f;
            sp.z = z;
            if (!ms) {
                scene.sprites[slot] = std::move(sp);
                return true;
            }
            scene.sprites[slot] = sp;
            scene.sprites[slot].alpha = 0;
            return scene.animate(slot, sp, ms, true);
        }
        if (kind == 0x98) {
            if (!numbers(bank) || u32(bank) > 5)
                return false;
            for (auto it = scene.sprites.begin(); it != scene.sprites.end();) {
                int index = it++->first;
                if (index >= 0 && (!bank || index / 4096 == bank))
                    scene.remove(index);
            }
            return true;
        }
        if (kind == 0x96) {
            if (!numbers(bank, id, z, way) || u32(way) > 1 || (key = layer(bank, id, z)) < 0)
                return false;
            if (!way) {
                scene.remove(key);
                return true;
            }
            if (!scene.sprites.contains(key))
                return false;
            scene.sprites.at(key).hidden = false;
            return true;
        }
        int value = 0;
        if (kind == 0x94) {
            if (!numbers(bank, id, z, ms, way, x, y) || !coords(x, y))
                return false;
        } else if (kind == 0x95) {
            if (!numbers(bank, id, z, ms, way, value) || !opacity(value))
                return false;
        } else
            return false;
        key = layer(bank, id, z);
        if (key < 0 || !scene.sprites.contains(key) || !duration(ms) || ms > 10000 || u32(way) > 1)
            return false;
        auto sp = scene.sprites.at(key);
        if (kind == 0x94) {
            sp.x = float(x);
            sp.y = float(y);
        } else
            sp.alpha = min(1.f, float(value) / 255.f);
        if (!ms) {
            scene.sprites[key] = sp;
            return true;
        }
        return scene.animate(key, sp, ms, !way);
    }
    bool present(const Unit::Op &r) {
        int a, b, c, d, e, f;
        if (r.kind == 1 || r.kind == 0x3c)
            return say();
        if (r.kind >= 0x55 && r.kind <= 0x5b)
            return audio(r.kind);
        if (r.kind >= 0x94 && r.kind <= 0x98)
            return object(r.kind);
        switch (r.kind) {
        case 0x61:
            return numbers(a, b, c) && !c && background(a, b, 0, 0);
        case 0x62:
            if (!numbers(a, b, c, d, e, f) || b < 0 || b > 2 || !duration(c) ||
                !background(a, d, e, f))
                return false;
            scene.fadeMs = c;
            return true;
        case 0x63: {
            if (!numbers(a, b, c, d) || u32(a) > 4 || u32(b) > 2 || !duration(c) ||
                u32(d) > 0xffffff)
                return false;
            if (!a)
                scene.background.clear();
            scene.remove(a - 10);
            scene.clearColor = 0xff000000u | u32(d);
            scene.fadeMs = c;
            return true;
        }
        case 0x66:
        case 0x7e:
            return numbers(a, b) && pause(a, b);
        case 0x6c:
            if (!numbers(a, b, c, d) || !duration(a) || !coords(b, c) || !duration(d))
                return false;
            scene.shakeMs = a;
            scene.shakeX = float(b);
            scene.shakeY = float(c);
            return true;
        case 0x7c:
            if (composing || !numbers(a, b, c, d, e) || a || b != 4 || c || d || !duration(e))
                return false;
            composing = true;
            fade = e;
            return true;
        case 0x7d:
            if (!composing || r.arg)
                return false;
            composing = false;
            scene.fadeMs = fade;
            return pause(fade, 1);
        default:
            return command(r);
        }
    }
    void resetPage() {
        text.clear();
        notes.clear();
        timer = 0;
        skippable = false;
        ramps = {};
        scene.voice.clear();
        scene.effect.clear();
        scene.stopEffect = false;
        scene.fadeMs = scene.motionMs = scene.shakeMs = 0;
        scene.tracks.clear();
        scene.entrances.clear();
    }
    bool play() {
        resetPage();
        size_t before = steps;
        while (!ended) {
            auto r = next();
            if (!r)
                return false;
            if (!present(*r))
                return error("CD3 指令或参数不支持 " + to_string(r->kind));
            if (!text.empty() || timer) {
                if (composing)
                    return error("未结束的合成段");
                return true;
            }
            if (steps - before > 262144)
                return error("CD3 等待前指令过多");
        }
        return false;
    }
};
} // namespace xuse
