#pragma once
#include "script.hpp"
#include "font.hpp"
#include "runtime/sound.hpp"

namespace caramel {
struct Graphic {
    string key;
    int w = 0, h = 0;
    // The face cut-out is the enclosed transparent component of exactly
    // the same width and height as the numbered expression sheet.
    struct Hole {
        int x, y, w, h;
    };
    vector<Hole> holes;
    bool scanned = false;
    void scan(const Bitmap &b) {
        scanned = true;
        vector<u8> seen(size_t(w) * h, 0);
        vector<int> pending;
        auto add = [&](int pos) {
            if (!seen[pos] && !(b.pixels[pos] >> 24)) {
                pending.push_back(pos);
                seen[pos] = 1;
            }
        };
        for (int start = 0; start < w * h; ++start) {
            add(start);
            if (pending.empty())
                continue;
            int left = w, right = 0, top = h, bottom = 0;
            while (!pending.empty()) {
                int pos = pending.back();
                pending.pop_back();
                int x = pos % w, y = pos / w;
                left = min(left, x);
                right = max(right, x);
                top = min(top, y);
                bottom = max(bottom, y);
                if (x)
                    add(pos - 1);
                if (x + 1 < w)
                    add(pos + 1);
                if (y)
                    add(pos - w);
                if (y + 1 < h)
                    add(pos + w);
            }
            if (left > 0 && top > 0 && right + 1 < w && bottom + 1 < h && holes.size() < 4096)
                holes.push_back({left, top, right - left + 1, bottom - top + 1});
        }
    }
};
struct Portrait {
    const Graphic *body = nullptr, *face = nullptr;
    int x = 0, y = 0;
};
struct Animation {
    struct Frame {
        const Graphic *graphic;
        int ms, x, y;
        string cue;
    };
    vector<Frame> frames;
    int duration = 0;
    bool loop = false;
    const Frame &sample(int ms) const {
        ms = loop ? ms % duration : min(ms, duration - 1);
        for (auto &f : frames) {
            if (ms < f.ms)
                return f;
            ms -= f.ms;
        }
        return frames.back();
    }
};
struct Program : Archive {
    Typography type;
    map<string, Unit> scripts;
    map<string, Graphic> images;
    map<string, Portrait> actors;
    map<string, Animation> animations;
    set<string> sounds;
    size_t globalCount = 0;
    bool compile() {
        if (!type.load(*this))
            return fail("FNT2 字体数据损坏");
        size_t budget = 32u << 20;
        vector<string> keys;
        for (auto &[k, e] : files)
            if (k.ends_with(".scb"))
                keys.push_back(k);
        if (keys.size() > 2048 || !files.contains("start.scb"))
            return fail("缺少 start.scb 或剧本过多");
        sort(keys.begin(), keys.end());
        for (auto &k : keys) {
            auto b = read(k, 8u << 20);
            if (b.empty() || b.size() > budget)
                return fail("剧本大小或压缩数据无效 " + k);
            budget -= b.size();
            hash(string_view((const char *)b.data(), b.size()));
            auto &u = scripts[k];
            if (!u.read(k, b))
                return fail("SCB 表结构或版本不支持 " + k);
            if (k == "global.scb")
                globalCount = u.variables.size();
        }
        for (auto &[k, u] : scripts) {
            if (!u.decode(globalCount))
                return fail("字节码或跳转无效 " + k);
            for (auto &[pc, in] : u.instructions) {
                auto &s = in.names[0];
                if (in.op == Op::Message && !type.prepare(k, pc, u.encoded[uint16_t(in.arg[0])]))
                    return fail("正文或原始字形无效 " + k + " #" + to_string(pc));
                if (in.op == Op::Transfer && (!legal(s) || !scripts.contains(s + ".scb")))
                    return fail("找不到目标剧本 " + s);
                if (in.op == Op::Call &&
                    (!scripts.contains("sub.scb") || !scripts.at("sub.scb").labels.contains(s)))
                    return fail("找不到子程序 " + s);
            }
        }
        return true;
    }
    bool bitmap(const string &key, Bitmap &b) const {
        auto data = read(key, 16u << 20);
        size_t pixels = 8u << 20;
        if (!key.ends_with(".png") || data.size() < 45 ||
            memcmp(data.data(), "\x89PNG\r\n\x1a\n", 8) ||
            memcmp(data.data() + data.size() - 8, "IEND", 4))
            return false;
        return b.decode(data, pixels);
    }
    Graphic *image(const string &stem, bool cutouts = false) {
        auto key = stem + ".png";
        auto found = images.find(key);
        if (found != images.end() && (!cutouts || found->second.scanned))
            return &found->second;
        Bitmap b;
        if (!legal(stem) || !bitmap(key, b)) {
            fail("图片缺少或损坏 " + key);
            return nullptr;
        }
        auto &pic = images[key];
        pic.key = key;
        pic.w = b.w;
        pic.h = b.h;
        if (cutouts)
            pic.scan(b);
        return &pic;
    }
    const Portrait *portrait(const string &name) {
        if (auto it = actors.find(name); it != actors.end())
            return &it->second;
        if (name.size() < 5)
            return nullptr;
        auto front = image(name);
        if (!front)
            return nullptr;
        Portrait p;
        auto body = name.substr(0, 3) + "_" + name.substr(5);
        if (files.contains(body + ".png")) {
            auto base = image(body, true);
            if (!base)
                return nullptr;
            int matches = 0;
            for (auto &h : base->holes)
                if (h.w == front->w && h.h == front->h) {
                    p.x = h.x;
                    p.y = h.y;
                    ++matches;
                }
            if (matches != 1) {
                fail("差分区域缺失或不唯一 " + name);
                return nullptr;
            }
            p.body = base;
            p.face = front;
        } else {
            if (name.size() > 5 && name.substr(5) != "_") {
                fail("缺少立绘主体 " + body);
                return nullptr;
            }
            p.body = front;
        }
        return &actors.emplace(name, p).first->second;
    }
    const Animation *animation(const string &name) {
        if (auto it = animations.find(name); it != animations.end())
            return &it->second;
        auto b = read(name + ".anb", 2u << 20);
        if (!legal(name) || b.size() < 8)
            return nullptr;
        Cursor cursor{b};
        string mode;
        if (!cursor.stringZ(mode, 16) || (mode != "end" && mode != "loop") || cursor.left() < 2)
            return nullptr;
        u32 n = le16(cursor.take(2));
        if (!n || n > 4096)
            return nullptr;
        Animation a;
        a.loop = mode == "loop";
        while (n--) {
            string file;
            if (!cursor.stringZ(file) || cursor.left() < 7)
                return nullptr;
            auto q = cursor.take(6);
            string cue;
            if (!cursor.stringZ(cue, 32) || (!cue.empty() && !legal(cue)))
                return nullptr;
            int ms = le16(q), x = int16_t(le16(q + 2)), y = int16_t(le16(q + 4));
            if (!ms || a.duration + ms > 3600000)
                return nullptr;
            auto g = image(lower(file));
            if (!g)
                return nullptr;
            a.duration += ms;
            a.frames.push_back({g, ms, x, y, lower(std::move(cue))});
        }
        if (cursor.left())
            return nullptr;
        return &animations.emplace(name, std::move(a)).first->second;
    }
    static bool audioStream(Span b) {
        bool end = false;
        u32 sequence = 0, serial = 0;
        for (size_t i = 0; i < b.size();) {
            if (end || b.size() - i < 27)
                return false;
            auto h = b.data() + i;
            if (memcmp(h, "OggS", 4) || h[4] || (h[5] & ~7) || le(h + 18) != sequence++)
                return false;
            size_t size = 27 + h[26], data = 0;
            if (size > b.size() - i)
                return false;
            for (size_t pos = 27; pos < size; ++pos)
                data += h[pos];
            if (data > b.size() - i - size)
                return false;
            if (!i) {
                auto q = h + size;
                if (!(h[5] & 2) || data < 30 || memcmp(q, "\x01vorbis", 7) || le(q + 7) || !q[11] ||
                    q[11] > 2 || le(q + 12) < 8000 || le(q + 12) > 192000)
                    return false;
                serial = le(h + 14);
            } else if (serial != le(h + 14) || h[5] & 2)
                return false;
            end = h[5] & 4;
            i += size + data;
        }
        return end && sequence > 1;
    }
    bool audio(const string &name) {
        if (sounds.contains(name))
            return true;
        if (!legal(name))
            return fail("非法声音路径");
        string key = name + ".ogg";
        bool ogg = files.contains(key);
        bool wav = files.contains(name + ".wav");
        if (ogg == wav)
            return fail("声音缺少或重名 " + name);
        if (ogg) {
            auto b = read(key);
            if (!audioStream(b))
                return fail("Vorbis 损坏 " + name);
        } else {
            Vorbis lib;
            Track test(lib);
            if (!test.open(*this, name, false) || !test.wavSize ||
                test.wavSize % (2 * test.channels) || !test.refill())
                return fail("PCM 损坏 " + name);
        }
        sounds.insert(name);
        return true;
    }
};
} // namespace caramel
